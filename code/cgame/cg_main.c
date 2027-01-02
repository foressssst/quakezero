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

#include "../ui/ui_shared.h"
displayContextDef_t cgDC;

static int cg_forceModelModCounts[7] = { -1, -1, -1, -1, -1, -1, -1 };
static int cg_hudFilesModCount = -1;
static int cg_announcerModCount = -1;

static void CG_RegisterSounds(void);

void CG_Init(int serverMessageNum, int serverCommandSequence, int clientNum);
void CG_RegisterCvars(void);
void CG_Shutdown(void);
static float CG_ChatBarY(void);
static float CG_ChatBarWidth(void);
static int CG_ChatFieldChars(void);
static void CG_ClientSteamID(int clientNum, uint64_t* out);
static void CG_SetClientTalking(int clientNum, int talking);

Q_EXPORT intptr_t vmMain(int command, intptr_t arg0, intptr_t arg1, intptr_t arg2, intptr_t arg3, intptr_t arg4, intptr_t arg5, intptr_t arg6, intptr_t arg7, intptr_t arg8, intptr_t arg9, intptr_t arg10, intptr_t arg11) {
    floatint_t fi;

    switch (command) {
        case CG_INIT:
            CG_Init(arg0, arg1, arg2);
            cg.resumeSpectating = arg3;
            return 0;
        case CG_REGISTER_CVARS:
            CG_RegisterCvars();
            return 0;
        case CG_SHUTDOWN:
            CG_Shutdown();
            return 0;
        case CG_CONSOLE_COMMAND:
            return CG_ConsoleCommand();
        case CG_DRAW_ACTIVE_FRAME:
            cg.timeFraction = (arg3 > 0 && arg3 < 1000) ? (float)arg3 / 1000.0f : 0.0f;
            CG_DrawActiveFrame(arg0, arg1, arg2);
            return !cg.demoPlayback && cg.snap && cg.joinMenuCloseTime &&
                   cgs.clientinfo[cg.clientNum].team == TEAM_SPECTATOR;
        case CG_CROSSHAIR_PLAYER:
            return CG_CrosshairPlayer();
        case CG_LAST_ATTACKER:
            return CG_LastAttacker();
        case CG_KEY_EVENT:
            CG_KeyEvent(arg0, arg1);
            return 0;
        case CG_MOUSE_EVENT:
            cgDC.cursorx = cgs.cursorX;
            cgDC.cursory = cgs.cursorY;
            CG_MouseEvent(arg0, arg1);
            return 0;
        case CG_EVENT_HANDLING:
            return CG_EventHandling(arg0);
        case CG_LAST_CHAT_COMMAND:
            CG_LastChatCommand();
            return 0;
        case CG_LAST_CHAT_COMMAND2:
            CG_LastChatCommand2();
            return 0;
        case CG_SET_KEY_CATCHER:
            CG_SetKeyCatcher();
            return 0;
        case CG_CLEAR_KEY_CATCHER:
            CG_ClearKeyCatcher();
            return 0;
        case CG_LEVEL_TIMER:
            return cg.levelTimerMsec;
        case CG_CHAT_BAR_Y:
            fi.f = CG_ChatBarY();
            return fi.i;
        case CG_CHAT_BAR_WIDTH:
            fi.f = CG_ChatBarWidth();
            return fi.i;
        case CG_CHAT_FIELD_CHARS:
            return CG_ChatFieldChars();
        case CG_CLIENT_STEAM_ID:
            CG_ClientSteamID(arg0, (uint64_t*)arg1);
            return 0;
        case CG_SET_CLIENT_TALKING:
            CG_SetClientTalking(arg0, arg1);
            return 0;
        case CG_DEMO_REWIND:
            CG_DemoRewind(arg0, arg1);
            return 0;
        case CG_DEMO_SKIP:
            CG_DemoSkip(arg0);
            return 0;
        case CG_PREFETCH_CLIENT:
            CG_PrefetchClient(arg0, (const char*)arg1);
            return 0;
        case CG_STREAMER_STATE:
            CG_StreamerState();
            return 0;
        case CG_HUDEDIT_ACTIVE:
            return CG_HudEdit_Active();
        default:
            CG_Error("vmMain: unknown command %i", command);
            break;
    }
    return -1;
}

static float CG_ChatBarY(void) {
    qboolean intermission = (cg.predictedPlayerState.pm_type == PM_INTERMISSION);

    return intermission ? 455.0f : 413.0f;
}

static float CG_ChatBarWidth(void) {
    qboolean intermission = (cg.predictedPlayerState.pm_type == PM_INTERMISSION);

    return intermission ? 300.0f : 640.0f;
}

static int CG_ChatFieldChars(void) {
    qboolean intermission = (cg.predictedPlayerState.pm_type == PM_INTERMISSION);

    return intermission ? 30 : 73;
}

static void CG_ClientSteamID(int clientNum, uint64_t* out) {
    *out = 0;
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }
    if (!cgs.clientinfo[clientNum].infoValid) {
        return;
    }
    *out = cgs.clientinfo[clientNum].steamId;
}

static void CG_SetClientTalking(int clientNum, int talking) {
    if (clientNum < 0 || clientNum >= MAX_CLIENTS) {
        return;
    }
    cgs.clientinfo[clientNum].talking = (qboolean)talking;
    cgs.clientinfo[clientNum].talkingTime = cg.time;
}

cg_t cg;
cgs_t cgs;
centity_t cg_entities[MAX_GENTITIES];
weaponInfo_t cg_weapons[CG_NET_INDEXES];
itemInfo_t cg_items[MAX_ITEMS];

vmCvar_t cg_railTrailTime;
vmCvar_t cg_railImpactScale;
vmCvar_t cg_centertime;
vmCvar_t cg_swingSpeed;
vmCvar_t cg_shadows;
vmCvar_t cg_drawFPS;
vmCvar_t cg_drawSnapshot;
vmCvar_t cg_draw3dIcons;
vmCvar_t cg_drawIcons;
vmCvar_t cg_drawAmmoWarning;
vmCvar_t cg_drawCrosshair;
vmCvar_t cg_drawRewards;
vmCvar_t cg_drawRewardsRowSize;
vmCvar_t cg_crosshairSize;
vmCvar_t cg_crosshairX;
vmCvar_t cg_crosshairY;
vmCvar_t cg_crosshairHealth;
vmCvar_t cg_healthColorLevels;
vmCvar_t cg_healthLow;
vmCvar_t cg_healthMid;
vmCvar_t cg_draw2D;
vmCvar_t cg_drawStatus;
vmCvar_t cg_animSpeed;
vmCvar_t cg_debugAnim;
vmCvar_t cg_debugEvents;
vmCvar_t cg_errorDecay;
vmCvar_t cg_nopredict;
vmCvar_t cg_noPlayerAnims;
vmCvar_t cg_showmiss;
vmCvar_t cg_footsteps;
vmCvar_t cg_addMarks;
vmCvar_t cg_brassTime;
vmCvar_t cg_viewsize;
vmCvar_t cg_drawGun;
vmCvar_t cg_gunSkin;
vmCvar_t r_dynamicLight;
vmCvar_t cg_gun_frame;
vmCvar_t cg_gun_x;
vmCvar_t cg_gun_y;
vmCvar_t cg_gun_z;
vmCvar_t cg_tracerChance;
vmCvar_t cg_tracerWidth;
vmCvar_t cg_tracerLength;
vmCvar_t cg_autoswitch;
vmCvar_t cg_simpleItems;
vmCvar_t cg_skipItems;
vmCvar_t cg_fov;
vmCvar_t cg_zoomFov;
vmCvar_t cg_thirdPerson;
vmCvar_t cg_thirdPersonRange;
vmCvar_t cg_thirdPersonAngle;
vmCvar_t cg_lagometer;
vmCvar_t cg_drawAttacker;
vmCvar_t cg_teamChatTime;
vmCvar_t cg_teamChatHeight;
vmCvar_t cg_stats;
vmCvar_t cg_paused;
vmCvar_t cg_blood;

vmCvar_t cg_gibCount;
vmCvar_t cg_gibColor;
vmCvar_t cg_workshopGibsBrightness;
vmCvar_t cg_workshopGibsColor;
vmCvar_t cg_gibJump;
vmCvar_t cg_gibVelocity;
vmCvar_t cg_gibVelocityRandomness;
vmCvar_t cg_gibDirScale;
vmCvar_t cg_gibOriginOffset;
vmCvar_t cg_gibOriginOffsetZ;
vmCvar_t cg_gibRandomness;
vmCvar_t cg_gibRandomnessZ;
vmCvar_t cg_gibTime;
vmCvar_t cg_gibStepTime;
vmCvar_t cg_gibBounceFactor;
vmCvar_t cg_gibGravity;
vmCvar_t cg_gibSparksSize;
vmCvar_t cg_gibSparksColor;
vmCvar_t cg_gibSparksHighlight;
vmCvar_t cg_gibFloatingVelocity;
vmCvar_t cg_gibFloatingRandomness;
vmCvar_t cg_gibFloatingOriginOffset;
vmCvar_t cg_gibFloatingOriginOffsetZ;

vmCvar_t cg_predictItems;
vmCvar_t cg_deferPlayers;
vmCvar_t cg_drawTeamOverlay;
vmCvar_t cg_teamChatsOnly;

vmCvar_t cg_hudFiles;
vmCvar_t cg_scorePlum;
vmCvar_t cg_pmove_msec;
vmCvar_t cg_cameraMode;
vmCvar_t cg_cameraOrbit;
vmCvar_t cg_cameraOrbitDelay;
vmCvar_t cg_timescaleFadeEnd;
vmCvar_t cg_timescaleFadeSpeed;
vmCvar_t cg_timescale;

vmCvar_t cg_smallFont;
vmCvar_t cg_bigFont;

vmCvar_t cg_trueLightning;

vmCvar_t cg_currentSelectedPlayer;
vmCvar_t cg_enableDust;
vmCvar_t cg_recordSPDemo;
vmCvar_t cg_recordSPDemoName;
vmCvar_t ui_singlePlayerActive;
vmCvar_t cg_obeliskRespawnDelay;
vmCvar_t cg_lightningStyle;
vmCvar_t cg_screenDamage;
vmCvar_t cg_kickScale;

vmCvar_t cg_armorTiered;
vmCvar_t cg_latencyStats;
vmCvar_t cg_allowTaunt;
vmCvar_t cg_announcer;
vmCvar_t cg_autoHop;
vmCvar_t cg_predictLocalRailshots;
vmCvar_t cg_bob;
vmCvar_t cg_fallKick;
vmCvar_t cg_smoothStep;
vmCvar_t cg_smoothDucking;
vmCvar_t cg_smoothPlayers;
vmCvar_t cg_bubbleTrail;
vmCvar_t cg_buzzerSound;
vmCvar_t cg_crosshairBrightness;
vmCvar_t cg_crosshairColor;
vmCvar_t cg_crosshairHitColor;
vmCvar_t cg_crosshairReload;
vmCvar_t cg_crosshairReloadColor;
vmCvar_t cg_crosshairHitStyle;
vmCvar_t cg_crosshairHitTime;
vmCvar_t cg_crosshairAutoScale;
vmCvar_t cg_crosshairPulse;
vmCvar_t cg_crosshairStyle;
vmCvar_t cg_crosshairShape;
vmCvar_t cg_crosshairSides;
vmCvar_t cg_crosshairScale;
vmCvar_t cg_crosshairThickness;
vmCvar_t cg_crosshairGap;
vmCvar_t cg_crosshairLength;
vmCvar_t cg_crosshairInnerAlpha;
vmCvar_t cg_crosshairOuter;
vmCvar_t cg_crosshairOuterThickness;
vmCvar_t cg_crosshairOuterGap;
vmCvar_t cg_crosshairOuterLength;
vmCvar_t cg_crosshairOuterAlpha;
vmCvar_t cg_crosshairDot;
vmCvar_t cg_crosshairDotSize;
vmCvar_t cg_crosshairDotAlpha;
vmCvar_t cg_crosshairOutline;
vmCvar_t cg_crosshairOutlineThickness;
vmCvar_t cg_crosshairOutlineAlpha;
vmCvar_t cg_crosshairOutlineRGB;
vmCvar_t cg_crosshairRGB;
vmCvar_t cg_crosshairUseRGB;
vmCvar_t cg_crosshairDynamic;
vmCvar_t cg_crosshairDynamicSize;
vmCvar_t cg_crosshairPreset;
vmCvar_t cg_crosshairInner;
vmCvar_t cg_crosshairVertical;
vmCvar_t cg_crosshairVerticalLength;
vmCvar_t cg_crosshairOuterVertical;
vmCvar_t cg_crosshairOuterVerticalLength;
vmCvar_t cg_damagePlum;
vmCvar_t cg_damagePlumColorStyle;
vmCvar_t cg_damagePlumStack;
vmCvar_t cg_damagePlumStackTime;
vmCvar_t cg_damagePlumScale;
vmCvar_t cg_damagePlumOutline;
vmCvar_t cg_damagePlumColor;
vmCvar_t cg_damagePlumYellow;
vmCvar_t cg_damagePlumOrange;
vmCvar_t cg_damagePlumRed;
vmCvar_t cg_damagePlumOutlineColor;
vmCvar_t cg_damagePlumStackWeapons;
vmCvar_t cg_damagePlumPosition;
vmCvar_t cg_damagePlumMotion;
vmCvar_t cg_damagePlumPop;
vmCvar_t cg_deadBodyColor;
vmCvar_t cg_deadBodyDarken;
vmCvar_t cg_drawCrosshairTeamHealth;
vmCvar_t cg_drawFragMessages;
vmCvar_t cg_drawFullWeaponBar;
vmCvar_t cg_drawItemPickups;
vmCvar_t cg_drawCheckpointRemaining;
vmCvar_t cg_drawSpecMessages;
vmCvar_t cg_drawPregameMessages;
vmCvar_t cg_drawTieredArmorAvailability;
vmCvar_t cg_enemyFrozenColor;
vmCvar_t cg_enemyHeadColor;
vmCvar_t cg_enemyLowerColor;
vmCvar_t cg_enemyUpperColor;
vmCvar_t cg_teamOutline;
vmCvar_t cg_teamOutlineColor;
vmCvar_t cg_teamOutlineEdge;
vmCvar_t cg_freezeTotals;
vmCvar_t cg_drawScoreGap;
vmCvar_t cg_enemyOutline;
vmCvar_t cg_enemyOutlineColor;
vmCvar_t cg_enemyOutlineEdge;
vmCvar_t cg_flagStyle;
vmCvar_t cg_forceEnemyModel;
vmCvar_t cg_forceTeamModel;
vmCvar_t cg_hitBeep;
vmCvar_t cg_predictHitBeep;
vmCvar_t cg_damageSound;
vmCvar_t cg_stackHitSounds;
vmCvar_t cg_stackHitSoundsTimeout;
vmCvar_t cg_impactSparks;
vmCvar_t cg_impactSparksLifetime;
vmCvar_t cg_impactSparksSize;
vmCvar_t cg_impactSparksVelocity;
vmCvar_t cg_itemFx;
vmCvar_t cg_itemTimers;
vmCvar_t cg_spawnPeek;
vmCvar_t cg_spawnPeekSpawns;
vmCvar_t cg_spawnPeekItems;
vmCvar_t cg_spawnPeekScale;
vmCvar_t cg_spawnPeekThroughWalls;
vmCvar_t cg_spawnPeekSelf;
vmCvar_t cg_spawnPeekPanel;
vmCvar_t cg_spawnPeekHeat;
vmCvar_t cg_spawnPeekSim;
vmCvar_t cg_spawnPeekWeighted;
vmCvar_t cg_killBeep;
vmCvar_t cg_levelTimerDirection;
vmCvar_t cg_lightningImpact;
vmCvar_t cg_lowAmmoWarningPercentile;
vmCvar_t cg_lowAmmoWarningSound;
vmCvar_t cg_muzzleFlash;
vmCvar_t cg_obituaryRowSize;
vmCvar_t cg_obituaryDirectHit;
vmCvar_t cg_obituaryHighlight;
vmCvar_t cg_playerLean;
vmCvar_t cg_plasmaStyle;
vmCvar_t cg_railStyle;
vmCvar_t cg_railCenter;
vmCvar_t ch_animateRewardIcons;
vmCvar_t cg_animateChatBalloon;
vmCvar_t ch_animateScroll;
vmCvar_t cg_zoomAnimationTime;
vmCvar_t cg_drawCgaz;
vmCvar_t cg_cgazY;
vmCvar_t cg_fovAspect;
vmCvar_t cg_cgazHeight;
vmCvar_t cg_drawBrightItems;
vmCvar_t cg_brightItemsConfig;
vmCvar_t cg_brightItemsOutline;
vmCvar_t cg_brightItemsOutlineColor;
vmCvar_t cg_brightItemsOutlineEdge;
vmCvar_t cg_brightWeaponsShader;
vmCvar_t cg_drawBrightWeapons;
vmCvar_t cg_brightWeaponsBrightness;
vmCvar_t cg_brightWeaponsOutline;
vmCvar_t cg_brightWeaponsOutlineColor;
vmCvar_t cg_brightWeaponsOutlineEdge;
vmCvar_t ch_chatLines;
vmCvar_t ch_chatScale;
vmCvar_t ch_predictLocalProjectiles;
vmCvar_t ch_drawLocalTime;
vmCvar_t ch_drawSpectators;
vmCvar_t ch_drawTargetStatus;
vmCvar_t ch_autoStats;
vmCvar_t cg_demoKeys;
vmCvar_t cg_videoRecording;
vmCvar_t ch_followKiller;
vmCvar_t ch_recordingDemo;
vmCvar_t cg_ambient;
vmCvar_t ch_gameEvents;
vmCvar_t ch_recordMessage;
vmCvar_t cg_lightningOpacity;
vmCvar_t cg_lightningColor;
vmCvar_t cg_santaHats;
vmCvar_t cg_drawAccuracy;
vmCvar_t cg_demoSkipPauses;
vmCvar_t cg_demoRecording;
vmCvar_t cg_demoName;
vmCvar_t cg_rocketStyle;
vmCvar_t cg_raceBeep;
vmCvar_t cg_screenDamage_Self;
vmCvar_t cg_screenDamage_Team;
vmCvar_t cg_simpleItemsBob;
vmCvar_t cg_simpleItemsHeightOffset;
vmCvar_t cg_simpleItemsRadius;
vmCvar_t cg_simpleItemsBrightness;
vmCvar_t cg_simpleItemsOpacity;
vmCvar_t cg_speedometer;
vmCvar_t cg_switchOnEmpty;
vmCvar_t cg_switchToEmpty;
vmCvar_t cg_teamFrozenColor;
vmCvar_t cg_teamHeadColor;
vmCvar_t cg_teamLowerColor;
vmCvar_t cg_teamUpperColor;
vmCvar_t cg_thirdPersonPitch;
vmCvar_t cg_trueShotgun;
vmCvar_t cg_vignette;
vmCvar_t cg_waterWarp;
vmCvar_t cg_weaponBar;
vmCvar_t cg_zoomOutOnDeath;
vmCvar_t cg_zoomScaling;
vmCvar_t cg_zoomSensitivity;
vmCvar_t cg_zoomToggle;
vmCvar_t cg_drawInputCmds;
vmCvar_t cg_drawTeamOverlayOpacity;
vmCvar_t cg_drawTeamOverlaySize;
vmCvar_t cg_drawTeamOverlayX;
vmCvar_t cg_drawTeamOverlayY;
vmCvar_t cg_impactMarkTime;
vmCvar_t cg_chatbeep;
vmCvar_t cg_teamChatBeep;
vmCvar_t cg_voteBeep;
vmCvar_t cg_useSound;
vmCvar_t cg_gametype;
vmCvar_t cg_svFps;
vmCvar_t cg_comMaxfps;

vmCvar_t cg_announcerLastStandingVO;
vmCvar_t cg_announcerLeadsVO;
vmCvar_t cg_announcerRewardsVO;
vmCvar_t cg_announcerTiesVO;

vmCvar_t s_announcerVolume;
vmCvar_t s_killBeepVolume;
vmCvar_t s_hitBeepVolume;
vmCvar_t s_damageSoundVolume;
vmCvar_t s_playSoundVolume;
vmCvar_t s_ownJumpVolume;
vmCvar_t s_ownPainVolume;
vmCvar_t cg_ownWeaponSounds;
vmCvar_t cg_forceEnemySounds;

vmCvar_t cg_weaponConfig;
vmCvar_t cg_weaponConfig_g;
vmCvar_t cg_weaponConfig_mg;
vmCvar_t cg_weaponConfig_sg;
vmCvar_t cg_weaponConfig_gl;
vmCvar_t cg_weaponConfig_rl;
vmCvar_t cg_weaponConfig_lg;
vmCvar_t cg_weaponConfig_rg;
vmCvar_t cg_weaponConfig_pg;
vmCvar_t cg_weaponConfig_bfg;
vmCvar_t cg_weaponConfig_gh;
vmCvar_t cg_weaponConfig_ng;
vmCvar_t cg_weaponConfig_pl;
vmCvar_t cg_weaponConfig_cg;
vmCvar_t cg_weaponConfig_hmg;
vmCvar_t cg_modeConfig;
vmCvar_t cg_modeConfig_ffa;
vmCvar_t cg_modeConfig_duel;
vmCvar_t cg_modeConfig_race;
vmCvar_t cg_modeConfig_tdm;
vmCvar_t cg_modeConfig_ca;
vmCvar_t cg_modeConfig_ctf;
vmCvar_t cg_modeConfig_1f;
vmCvar_t cg_modeConfig_ob;
vmCvar_t cg_modeConfig_har;
vmCvar_t cg_modeConfig_ft;
vmCvar_t cg_modeConfig_dom;
vmCvar_t cg_modeConfig_ad;
vmCvar_t cg_modeConfig_rr;
vmCvar_t cg_teamConfig_free;
vmCvar_t cg_teamConfig_red;
vmCvar_t cg_teamConfig_blue;
vmCvar_t cg_teamConfig_spec;
vmCvar_t cg_weaponColor_grenade;
vmCvar_t cg_grenadeOwnerColor;
vmCvar_t cg_weaponPrimary;

vmCvar_t cg_drawDemoHUD;
vmCvar_t cg_drawVersion;
vmCvar_t cg_freecam;
vmCvar_t cl_benchmark;
vmCvar_t cl_benchmarkLabel;
vmCvar_t cg_followKiller;
vmCvar_t cg_followPowerup;
vmCvar_t cg_specDuelHealthArmor;
vmCvar_t cg_specDuelHealthColor;
vmCvar_t cg_keepSpec;
vmCvar_t cg_specAutoFollow;
vmCvar_t cg_specFov;
vmCvar_t cg_specCrosshair;
vmCvar_t cg_specItemTimers;
vmCvar_t cg_specItemTimersSize;
vmCvar_t cg_specItemTimersX;
vmCvar_t cg_specItemTimersY;
vmCvar_t cg_specNames;
vmCvar_t cg_specTeamVitals;
vmCvar_t cg_splitClient;
vmCvar_t cg_specTeamVitalsHealthColor;
vmCvar_t cg_specTeamVitalsWidth;
vmCvar_t cg_specTeamVitalsY;

vmCvar_t cg_chatHistoryLength;
vmCvar_t cg_chatMaxRepeats;
vmCvar_t cg_chatWidth;
vmCvar_t cg_complaintWarning;
vmCvar_t cg_drawCrosshairTeamHealthSize;
vmCvar_t cg_drawInputCmdsSize;
vmCvar_t cg_drawInputCmdsX;
vmCvar_t cg_drawInputCmdsY;
vmCvar_t cg_drawSprites;
vmCvar_t cg_drawSpriteSelf;
vmCvar_t cg_enemyCrosshairNames;
vmCvar_t cg_enemyCrosshairNamesOpacity;
vmCvar_t cg_lowAmmoWeaponBarWarning;
vmCvar_t cg_selfOnTeamOverlay;
vmCvar_t cg_teammateCrosshairNames;
vmCvar_t cg_teammateCrosshairNamesOpacity;
vmCvar_t cg_teammateNames;
vmCvar_t cg_useItemMessage;
vmCvar_t cg_useItemWarning;
vmCvar_t cg_voiceChatIndicator;

vmCvar_t cg_flagPOIs;
vmCvar_t cg_poiMaxSize;
vmCvar_t cg_poiMaxWidth;
vmCvar_t cg_poiMinWidth;
vmCvar_t cg_powerupPOIs;
vmCvar_t cg_teammatePOIs;
vmCvar_t cg_teammatePOIsMaxWidth;
vmCvar_t cg_teammatePOIsMinWidth;

vmCvar_t cg_smoke_SG;
vmCvar_t cg_smokeRadius_dust;
vmCvar_t cg_smokeRadius_flight;
vmCvar_t cg_smokeRadius_GL;
vmCvar_t cg_smokeRadius_haste;
vmCvar_t cg_smokeRadius_NG;
vmCvar_t cg_smokeRadius_RL;

vmCvar_t cg_drawDeadFriendTime;
vmCvar_t cg_drawHitFriendTime;
vmCvar_t cg_forceBlueTeamModel;
vmCvar_t cg_forceDrawCrosshair;
vmCvar_t cg_forceEnemySkin;
vmCvar_t cg_fullbright;
vmCvar_t cg_forceEnemyWeaponColor;
vmCvar_t cg_forceRedTeamModel;
vmCvar_t cg_forceTeamSkin;
vmCvar_t cg_forceTeamWeaponColor;
vmCvar_t cg_lightningImpactCap;
vmCvar_t cg_screenDamageAlpha;
vmCvar_t cg_screenDamageAlpha_Team;
vmCvar_t cg_scalePlayerModelsToBB;
vmCvar_t cg_ragdoll;
vmCvar_t cg_ragdollMax;
vmCvar_t cg_ragdollGibLifetime;

vmCvar_t cg_autoAction;
vmCvar_t cg_autoProjectileNudge;
vmCvar_t cg_predictLocalRailshots;

vmCvar_t cg_latchedHookOffset;
vmCvar_t cg_overheadNamesScale;
vmCvar_t cg_overheadNamesWidth;
vmCvar_t cg_preferredStartingWeapons;
vmCvar_t cg_projectileNudge;
vmCvar_t cg_weaponPrimaryQueued;

vmCvar_t cg_cameraSmartMode;
vmCvar_t cg_cameraThirdPersonSmartMode;
vmCvar_t cg_filter_angles;

vmCvar_t cg_disableLoadout_bfg;
vmCvar_t cg_disableLoadout_cg;
vmCvar_t cg_disableLoadout_gl;
vmCvar_t cg_disableLoadout_hmg;
vmCvar_t cg_disableLoadout_lg;
vmCvar_t cg_disableLoadout_mg;
vmCvar_t cg_disableLoadout_ng;
vmCvar_t cg_disableLoadout_pg;
vmCvar_t cg_disableLoadout_pm;
vmCvar_t cg_disableLoadout_rg;
vmCvar_t cg_disableLoadout_rl;
vmCvar_t cg_disableLoadout_sg;
vmCvar_t cg_disableLoadout_gh;
vmCvar_t cg_disableLoadout_gt;

vmCvar_t cg_blueTeamName;
vmCvar_t cg_redTeamName;
vmCvar_t cg_playerTeam;

vmCvar_t cg_playVoiceChats;
vmCvar_t cg_showVoiceText;

vmCvar_t cg_drawProfileImages;
vmCvar_t cg_ignoreMouseInput;
vmCvar_t cg_lastmsg;
vmCvar_t cg_stereoSeparation;
vmCvar_t cg_trackPlayer;

vmCvar_t ui_endMapVotingDisabled;
vmCvar_t ui_gameTypeVotingDisabled;
vmCvar_t ui_intermission;
vmCvar_t ui_mainmenu;
vmCvar_t ui_mapVotingDisabled;
vmCvar_t ui_voteactive;
vmCvar_t ui_votestring;
vmCvar_t ui_warmup;

vmCvar_t g_skipTrainingEnable;
vmCvar_t g_training;

vmCvar_t cg_loadout;
vmCvar_t cg_spectating;

vmCvar_t cg_damageReport;

typedef struct {
    vmCvar_t* vmCvar;
    char* cvarName;
    char* defaultString;
    int cvarFlags;
    char* minString;
    char* maxString;
} cvarTable_t;

static cvarTable_t cvarTable[] = {
    {&cg_autoswitch, "cg_autoswitch", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawGun, "cg_drawGun", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "3"},
    {&cg_gunSkin, "cg_gunSkin", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&r_dynamicLight, "r_dynamicLight", "1", CVAR_ARCHIVE | CVAR_USERSAVE, "0", "2"},
    {&cg_zoomFov, "cg_zoomfov", "30", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "10", "130"},
    {&cg_fov, "cg_fov", "100", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "10", "130"},
    {&cg_viewsize, "cg_viewsize", "100", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "30", "100"},
    {&cg_shadows, "cg_shadows", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_gibCount, "cg_gibCount", "15", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibColor, "cg_gibColor", "", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_workshopGibsBrightness, "cg_workshopGibsBrightness", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0.25", "2"},
    {&cg_workshopGibsColor, "cg_workshopGibsColor", "", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibJump, "cg_gibJump", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibVelocity, "cg_gibVelocity", "600", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibVelocityRandomness, "cg_gibVelocityRandomness", "250", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibDirScale, "cg_gibDirScale", "1.0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibOriginOffset, "cg_gibOriginOffset", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibOriginOffsetZ, "cg_gibOriginOffsetZ", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibRandomness, "cg_gibRandomness", "250", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibRandomnessZ, "cg_gibRandomnessZ", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibTime, "cg_gibTime", "1000", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibStepTime, "cg_gibStepTime", "50", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibBounceFactor, "cg_gibBounceFactor", "0.6", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibGravity, "cg_gibGravity", "800", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibSparksSize, "cg_gibSparksSize", "3.5", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibSparksColor, "cg_gibSparksColor", "", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibSparksHighlight, "cg_gibSparksHighlight", "", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibFloatingVelocity, "cg_gibFloatingVelocity", "125", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibFloatingRandomness, "cg_gibFloatingRandomness", "75", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibFloatingOriginOffset, "cg_gibFloatingOriginOffset", "30", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_gibFloatingOriginOffsetZ, "cg_gibFloatingOriginOffsetZ", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_draw2D, "cg_draw2D", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawStatus, "cg_drawStatus", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawFPS, "cg_drawFPS", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_drawSnapshot, "cg_drawSnapshot", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_draw3dIcons, "cg_draw3dIcons", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawIcons, "cg_drawIcons", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawAmmoWarning, "cg_drawAmmoWarning", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_drawAttacker, "cg_drawAttacker", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawCrosshair, "cg_drawCrosshair", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "29"},
    {&cg_drawRewards, "cg_drawRewards", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawRewardsRowSize, "cg_drawRewardsRowSize", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "9"},
    {&cg_crosshairSize, "cg_crosshairSize", "32", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "320"},
    {&cg_healthColorLevels, "cg_healthColorLevels", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_healthLow, "cg_healthLow", "80", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "200"},
    {&cg_healthMid, "cg_healthMid", "200", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "300"},
    {&cg_crosshairHealth, "cg_crosshairHealth", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_crosshairX, "cg_crosshairX", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-320", "320"},
    {&cg_crosshairY, "cg_crosshairY", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-240", "240"},
    {&cg_brassTime, "cg_brassTime", "2500", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "10000"},
    {&cg_simpleItems, "cg_simpleItems", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_skipItems, "cg_skipItems", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_addMarks, "cg_marks", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lagometer, "cg_lagometer", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_railTrailTime, "cg_railTrailTime", "400", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2000"},
    {&cg_railImpactScale, "cg_railImpactScale", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_gun_x, "cg_gunX", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-10", "10"},
    {&cg_gun_y, "cg_gunY", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-10", "20"},
    {&cg_gun_z, "cg_gunZ", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-8", "0"},
    {&cg_centertime, "cg_centertime", "3", CVAR_CHEAT},
    {&cg_swingSpeed, "cg_swingSpeed", "0.3", CVAR_CHEAT},
    {&cg_animSpeed, "cg_animspeed", "1", CVAR_CHEAT},
    {&cg_debugAnim, "cg_debuganim", "0", CVAR_CHEAT},
    {&cg_debugEvents, "cg_debugevents", "0", CVAR_CHEAT},
    {&cg_errorDecay, "cg_errordecay", "100", CVAR_USERSAVE | CVAR_VM_CREATED, "0", "100"},
    {&cg_nopredict, "cg_nopredict", "0", CVAR_VM_CREATED | CVAR_REPLICATE, "0", "1"},
    {&cg_noPlayerAnims, "cg_noplayeranims", "0", CVAR_CHEAT},
    {&cg_showmiss, "cg_showmiss", "0", 0},
    {&cg_footsteps, "cg_footsteps", "1", CVAR_CHEAT},
    {&cg_tracerChance, "cg_tracerchance", "0.4", CVAR_CHEAT},
    {&cg_tracerWidth, "cg_tracerwidth", "1", CVAR_CHEAT},
    {&cg_tracerLength, "cg_tracerlength", "100", CVAR_CHEAT},
    {&cg_thirdPersonRange, "cg_thirdPersonRange", "80", CVAR_CHEAT},
    {&cg_thirdPersonAngle, "cg_thirdPersonAngle", "0", CVAR_CHEAT},
    {&cg_thirdPerson, "cg_thirdPerson", "0", CVAR_CHEAT},
    {&cg_teamChatTime, "cg_teamChatTime", "3000", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "5000"},
    {&cg_teamChatHeight, "cg_teamChatHeight", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "8"},
    {&cg_predictItems, "cg_predictItems", "1", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_USERINFO | CVAR_ARCHIVE},
    {&cg_deferPlayers, "cg_deferPlayers", "1", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_drawTeamOverlay, "cg_drawTeamOverlay", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_stats, "cg_stats", "0", CVAR_CHEAT},
    {&cg_teamChatsOnly, "cg_teamChatsOnly", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_paused, "cl_paused", "0", CVAR_ROM},
    {&cg_blood, "com_blood", "1", CVAR_USERSAVE | CVAR_ARCHIVE},

    {&cg_currentSelectedPlayer, "cg_currentSelectedPlayer", "0", 0},
    {&cg_enableDust, "g_enableDust", "0", CVAR_SERVERINFO},
    {&cg_recordSPDemo, "ui_recordSPDemo", "0", 0},
    {&cg_recordSPDemoName, "ui_recordSPDemoName", "", 0},
    {&ui_singlePlayerActive, "ui_singlePlayerActive", "0", CVAR_USERINFO},
    {&cg_obeliskRespawnDelay, "g_obeliskRespawnDelay", "10", 0},
    {&cg_hudFiles, "cg_hudFiles", "ui/hud.txt", CVAR_USERSAVE | CVAR_REPLICATE},

    {&cg_cameraOrbit, "cg_cameraOrbit", "0", CVAR_CHEAT},
    {&cg_cameraOrbitDelay, "cg_cameraOrbitDelay", "50", CVAR_CHEAT},
    {&cg_timescaleFadeEnd, "cg_timescaleFadeEnd", "1", 0},
    {&cg_timescaleFadeSpeed, "cg_timescaleFadeSpeed", "0", 0},
    {&cg_timescale, "timescale", "1", CVAR_VM_CREATED, "0.1", "10"},
    {&cg_scorePlum, "cg_scorePlums", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_cameraMode, "com_cameraMode", "0", CVAR_CHEAT},

    {&cg_smallFont, "ui_smallFont", "0.25", CVAR_ROM},
    {&cg_bigFont, "ui_bigFont", "0.4", CVAR_ROM},

    {&cg_trueLightning, "cg_trueLightning", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lightningStyle, "cg_lightningStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "14"},
    {&cg_screenDamage, "cg_screenDamage", "0x700000C8", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_kickScale, "cg_kickScale", "0.25", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},

    {&cg_armorTiered, "cg_armorTiered", "0", CVAR_ROM},
    {&cg_latencyStats, "r_latencyStats", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_allowTaunt, "cg_allowTaunt", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_announcer, "cg_announcer", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "5"},
    {&cg_autoHop, "cg_autoHop", "1", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_USERINFO | CVAR_ARCHIVE},
    {&cg_predictLocalRailshots, "cg_predictLocalRailshots", "1", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_bob, "cg_bob", "0.25", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.0", "1.0"},
    {&cg_fallKick, "cg_fallKick", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_smoothStep, "cg_smoothStep", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_smoothDucking, "cg_smoothDucking", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_smoothPlayers, "cg_smoothPlayers", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_bubbleTrail, "cg_bubbleTrail", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_buzzerSound, "cg_buzzerSound", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_crosshairBrightness, "cg_crosshairBrightness", "1.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.0", "1.0"},
    {&cg_crosshairColor, "cg_crosshairColor", "25", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "26"},
    {&cg_crosshairHitColor, "cg_crosshairHitColor", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "26"},
    {&cg_crosshairReload, "cg_crosshairReload", "0", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "1"},
    {&cg_crosshairReloadColor, "cg_crosshairReloadColor", "1", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "1", "26"},
    {&cg_crosshairHitStyle, "cg_crosshairHitStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "8"},
    {&cg_crosshairHitTime, "cg_crosshairHitTime", "200.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.0", "1000.0"},
    {&cg_crosshairAutoScale, "cg_crosshairAutoScale", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_crosshairPulse, "cg_crosshairPulse", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_crosshairStyle, "cg_crosshairStyle", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairShape, "cg_crosshairShape", "1", CVAR_CG_CROSSHAIR_FLAGS, "0", "10"},
    {&cg_crosshairSides, "cg_crosshairSides", "15", CVAR_CG_CROSSHAIR_FLAGS, "0", "15"},
    {&cg_crosshairScale, "cg_crosshairScale", "1", CVAR_CG_CROSSHAIR_FLAGS, "0.25", "4"},
    {&cg_crosshairThickness, "cg_crosshairThickness", "2", CVAR_CG_CROSSHAIR_FLAGS, "0.5", "16"},
    {&cg_crosshairGap, "cg_crosshairGap", "4", CVAR_CG_CROSSHAIR_FLAGS, "0", "64"},
    {&cg_crosshairLength, "cg_crosshairLength", "6", CVAR_CG_CROSSHAIR_FLAGS, "0", "64"},
    {&cg_crosshairInnerAlpha, "cg_crosshairInnerAlpha", "1", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairOuter, "cg_crosshairOuter", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairOuterThickness, "cg_crosshairOuterThickness", "1.5", CVAR_CG_CROSSHAIR_FLAGS, "0.5", "16"},
    {&cg_crosshairOuterGap, "cg_crosshairOuterGap", "9", CVAR_CG_CROSSHAIR_FLAGS, "0", "64"},
    {&cg_crosshairOuterLength, "cg_crosshairOuterLength", "3", CVAR_CG_CROSSHAIR_FLAGS, "0", "64"},
    {&cg_crosshairOuterAlpha, "cg_crosshairOuterAlpha", "0.6", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairDot, "cg_crosshairDot", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairDotSize, "cg_crosshairDotSize", "2", CVAR_CG_CROSSHAIR_FLAGS, "0.5", "16"},
    {&cg_crosshairDotAlpha, "cg_crosshairDotAlpha", "1", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairOutline, "cg_crosshairOutline", "1", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairOutlineThickness, "cg_crosshairOutlineThickness", "1", CVAR_CG_CROSSHAIR_FLAGS, "0", "8"},
    {&cg_crosshairOutlineAlpha, "cg_crosshairOutlineAlpha", "0.65", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairOutlineRGB, "cg_crosshairOutlineRGB", "0x000000FF", CVAR_CG_CROSSHAIR_FLAGS},
    {&cg_crosshairRGB, "cg_crosshairRGB", "0xFFFFFFFF", CVAR_CG_CROSSHAIR_FLAGS},
    {&cg_crosshairUseRGB, "cg_crosshairUseRGB", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairDynamic, "cg_crosshairDynamic", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "3"},
    {&cg_crosshairDynamicSize, "cg_crosshairDynamicSize", "6", CVAR_CG_CROSSHAIR_FLAGS, "0", "32"},
    {&cg_crosshairPreset, "cg_crosshairPreset", "", CVAR_CG_CROSSHAIR_FLAGS},
    {&cg_crosshairInner, "cg_crosshairInner", "1", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairVertical, "cg_crosshairVertical", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairVerticalLength, "cg_crosshairVerticalLength", "6", CVAR_CG_CROSSHAIR_FLAGS, "0", "64"},
    {&cg_crosshairOuterVertical, "cg_crosshairOuterVertical", "0", CVAR_CG_CROSSHAIR_FLAGS, "0", "1"},
    {&cg_crosshairOuterVerticalLength, "cg_crosshairOuterVerticalLength", "3", CVAR_CG_CROSSHAIR_FLAGS, "0", "64"},
    {&cg_damagePlum, "cg_damagePlum", "g mg sg gl rl lg rg pg bfg gh cg ng pl hmg", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_damagePlumColorStyle, "cg_damagePlumColorStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "4"},
    {&cg_damagePlumStack, "cg_damagePlumStack", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "3"},
    {&cg_damagePlumStackTime, "cg_damagePlumStackTime", "750", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0",
     "2000"},
    {&cg_damagePlumScale, "cg_damagePlumScale", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.5", "4"},
    {&cg_damagePlumOutline, "cg_damagePlumOutline", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "4"},
    {&cg_damagePlumColor, "cg_damagePlumColor", "0xFFFFFFFF", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_damagePlumYellow, "cg_damagePlumYellow", "26", CVAR_USERSAVE | CVAR_ARCHIVE, "1", "999"},
    {&cg_damagePlumOrange, "cg_damagePlumOrange", "51", CVAR_USERSAVE | CVAR_ARCHIVE, "1", "999"},
    {&cg_damagePlumRed, "cg_damagePlumRed", "76", CVAR_USERSAVE | CVAR_ARCHIVE, "1", "999"},
    {&cg_damagePlumOutlineColor, "cg_damagePlumOutlineColor", "0x000000FF", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_damagePlumStackWeapons, "cg_damagePlumStackWeapons", "g mg sg gl rl lg rg pg bfg gh cg ng pl hmg", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_damagePlumPosition, "cg_damagePlumPosition", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_damagePlumMotion, "cg_damagePlumMotion", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "4"},
    {&cg_damagePlumPop, "cg_damagePlumPop", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_deadBodyColor, "cg_deadBodyColor", "0x101010FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_deadBodyDarken, "cg_deadBodyDarken", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawCrosshairTeamHealth, "cg_drawCrosshairTeamHealth", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_drawFragMessages, "cg_drawFragMessages", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawFullWeaponBar, "cg_drawFullWeaponBar", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawItemPickups, "cg_drawItemPickups", "3", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "7"},
    {&cg_drawCheckpointRemaining, "cg_drawCheckpointRemaining", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawSpecMessages, "cg_drawSpecMessages", "1", CVAR_USERSAVE | CVAR_VM_CREATED, "0", "1"},
    {&cg_drawPregameMessages, "cg_drawPregameMessages", "1", CVAR_USERSAVE | CVAR_VM_CREATED, "0", "1"},
    {&cg_drawTieredArmorAvailability, "cg_drawTieredArmorAvailability", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_enemyFrozenColor, "cg_enemyFrozenColor", "0xFFFFFFFF", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_enemyHeadColor, "cg_enemyHeadColor", "0x2a8000FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_enemyLowerColor, "cg_enemyLowerColor", "0x2a8000FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_enemyUpperColor, "cg_enemyUpperColor", "0x2a8000FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamOutline, "cg_teamOutline", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "3"},
    {&cg_teamOutlineColor, "cg_teamOutlineColor", "0x3090FFFF", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_teamOutlineEdge, "cg_teamOutlineEdge", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_freezeTotals, "cg_freezeTotals", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "2"},
    {&cg_drawScoreGap, "cg_drawScoreGap", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "2"},
    {&cg_enemyOutline, "cg_enemyOutline", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "3"},
    {&cg_enemyOutlineColor, "cg_enemyOutlineColor", "0xFF3030FF", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_enemyOutlineEdge, "cg_enemyOutlineEdge", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_flagStyle, "cg_flagStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "2"},
    {&cg_forceEnemyModel, "cg_forceEnemyModel", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_forceTeamModel, "cg_forceTeamModel", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_hitBeep, "cg_hitBeep", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "10"},
    {&cg_predictHitBeep, "cg_predictHitBeep", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "1"},
    {&cg_damageSound, "cg_damageSound", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "1"},
    {&cg_stackHitSounds, "cg_stackHitSounds", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "1"},
    {&cg_stackHitSoundsTimeout, "cg_stackHitSoundsTimeout", "500", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0",
     "2000"},
    {&cg_impactSparks, "cg_impactSparks", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_impactSparksLifetime, "cg_impactSparksLifetime", "250", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1000"},
    {&cg_impactSparksSize, "cg_impactSparksSize", "8", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "2", "16"},
    {&cg_impactSparksVelocity, "cg_impactSparksVelocity", "128", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-128", "128"},
    {&cg_itemFx, "cg_itemFx", "7", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "7"},
    {&cg_itemTimers, "cg_itemTimers", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeek, "cg_spawnPeek", "0", 0, "0", "1"},
    {&cg_spawnPeekSpawns, "cg_spawnPeekSpawns", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekItems, "cg_spawnPeekItems", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekScale, "cg_spawnPeekScale", "1.0", CVAR_USERSAVE | CVAR_ARCHIVE, "0.5", "4.0"},
    {&cg_spawnPeekThroughWalls, "cg_spawnPeekThroughWalls", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekSelf, "cg_spawnPeekSelf", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekPanel, "cg_spawnPeekPanel", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekHeat, "cg_spawnPeekHeat", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekSim, "cg_spawnPeekSim", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_spawnPeekWeighted, "cg_spawnPeekWeighted", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_killBeep, "cg_killBeep", "7", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "16"},
    {&cg_levelTimerDirection, "cg_levelTimerDirection", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lightningImpact, "cg_lightningImpact", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lowAmmoWarningPercentile, "cg_lowAmmoWarningPercentile", "0.20", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.01", "1.00"},
    {&cg_lowAmmoWarningSound, "cg_lowAmmoWarningSound", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_muzzleFlash, "cg_muzzleFlash", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_obituaryRowSize, "cg_obituaryRowSize", "5", CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "5"},
    {&cg_obituaryDirectHit, "cg_obituaryDirectHit", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_obituaryHighlight, "cg_obituaryHighlight", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "2"},
    {&cg_playerLean, "cg_playerLean", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "1"},
    {&cg_plasmaStyle, "cg_plasmaStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "3"},
    {&cg_railStyle, "cg_railStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "2"},
    {&cg_railCenter, "cg_railCenter", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&ch_animateRewardIcons, "ch_animateRewardIcons", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_animateChatBalloon, "cg_animateChatBalloon", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&ch_animateScroll, "ch_animateScroll", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_zoomAnimationTime, "cg_zoomAnimationTime", "150", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_drawCgaz, "cg_drawCgaz", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_cgazY, "cg_cgazY", "250", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "480"},
    {&cg_fovAspect, "cg_fovAspect", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_cgazHeight, "cg_cgazHeight", "8", CVAR_USERSAVE | CVAR_ARCHIVE, "1", "64"},
    {&cg_drawBrightItems, "cg_drawBrightItems", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "2"},
    {&cg_brightItemsConfig, "cg_brightItemsConfig", "default", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_brightItemsOutline, "cg_brightItemsOutline", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "3"},
    {&cg_brightItemsOutlineColor, "cg_brightItemsOutlineColor", "0xFFFFFFFF", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_brightItemsOutlineEdge, "cg_brightItemsOutlineEdge", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_brightWeaponsShader, "cg_brightWeaponsShader", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "1", "2"},
    {&cg_drawBrightWeapons, "cg_drawBrightWeapons", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_brightWeaponsBrightness, "cg_brightWeaponsBrightness", "1.0", CVAR_USERSAVE | CVAR_ARCHIVE, "0.0", "1.0"},
    {&cg_brightWeaponsOutline, "cg_brightWeaponsOutline", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "3"},
    {&cg_brightWeaponsOutlineColor, "cg_brightWeaponsOutlineColor", "0xFFFFFFFF", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_brightWeaponsOutlineEdge, "cg_brightWeaponsOutlineEdge", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&ch_chatLines, "ch_chatLines", "3", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&ch_chatScale, "ch_chatScale", "1", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0.5", "2"},
    {&ch_predictLocalProjectiles, "ch_predictLocalProjectiles", "0", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "1"},
    {&ch_drawLocalTime, "ch_drawLocalTime", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&ch_drawSpectators, "ch_drawSpectators", "1", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_USERINFO},
    {&cg_splitClient, "cg_splitClient", "", CVAR_USERINFO | CVAR_TEMP},
    {&ch_drawTargetStatus, "ch_drawTargetStatus", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&ch_autoStats, "ch_autoStats", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_demoKeys, "cg_demoKeys", "0", CVAR_ARCHIVE},
    {&cg_videoRecording, "cl_videoRecording", "0", CVAR_ROM},
    {&ch_followKiller, "ch_followKiller", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&ch_recordingDemo, "ch_recordingDemo", "0", CVAR_ARCHIVE},
    {&cg_ambient, "s_ambient", "1", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE | CVAR_LATCH},
    {&ch_gameEvents, "ch_gameEvents", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&ch_recordMessage, "ch_recordMessage", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_lightningOpacity, "cg_lightningOpacity", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lightningColor, "cg_lightningColor", "0", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_santaHats, "cg_santaHats", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_drawAccuracy, "cg_drawAccuracy", "0", CVAR_USERSAVE | CVAR_ARCHIVE, "0", "1"},
    {&cg_demoSkipPauses, "cg_demoSkipPauses", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_demoRecording, "cl_demorecording", "0", CVAR_ROM},
    {&cg_demoName, "cl_demoname", "", CVAR_ROM},
    {&cg_rocketStyle, "cg_rocketStyle", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "1", "3"},
    {&cg_raceBeep, "cg_raceBeep", "7", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "15"},
    {&cg_screenDamage_Self, "cg_screenDamage_Self", "0x00000000", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_screenDamage_Team, "cg_screenDamage_Team", "0x700000C8", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_simpleItemsBob, "cg_simpleItemsBob", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_simpleItemsHeightOffset, "cg_simpleItemsHeightOffset", "8", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "18"},
    {&cg_simpleItemsRadius, "cg_simpleItemsRadius", "15", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "8", "24"},
    {&cg_simpleItemsBrightness, "cg_simpleItemsBrightness", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0.25", "2"},
    {&cg_simpleItemsOpacity, "cg_simpleItemsOpacity", "1", CVAR_USERSAVE | CVAR_ARCHIVE, "0.1", "1"},
    {&cg_speedometer, "cg_speedometer", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "4"},
    {&cg_switchOnEmpty, "cg_switchOnEmpty", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_switchToEmpty, "cg_switchToEmpty", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_teamFrozenColor, "cg_teamFrozenColor", "0xFFFFFFFF", CVAR_USERSAVE | CVAR_ARCHIVE},
    {&cg_teamHeadColor, "cg_teamHeadColor", "0x808080FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamLowerColor, "cg_teamLowerColor", "0x808080FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamUpperColor, "cg_teamUpperColor", "0x808080FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_thirdPersonPitch, "cg_thirdPersonPitch", "-1", CVAR_CHEAT},
    {&cg_trueShotgun, "cg_trueShotgun", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_vignette, "cg_vignette", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_waterWarp, "cg_waterWarp", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_weaponBar, "cg_weaponBar", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "4"},
    {&cg_zoomOutOnDeath, "cg_zoomOutOnDeath", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_zoomScaling, "cg_zoomScaling", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_zoomSensitivity, "cg_zoomSensitivity", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "10"},
    {&cg_zoomToggle, "cg_zoomToggle", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawInputCmds, "cg_drawInputCmds", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_drawTeamOverlayOpacity, "cg_drawTeamOverlayOpacity", "0.75", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawTeamOverlaySize, "cg_drawTeamOverlaySize", "0.16", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.12", "0.22"},
    {&cg_drawTeamOverlayX, "cg_drawTeamOverlayX", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-640", "640"},
    {&cg_drawTeamOverlayY, "cg_drawTeamOverlayY", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "-480", "480"},
    {&cg_impactMarkTime, "cg_impactMarkTime", "10000", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "10000"},
    {&cg_chatbeep, "cg_chatbeep", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_teamChatBeep, "cg_teamChatBeep", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_voteBeep, "cg_voteBeep", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_useSound, "cg_useSound", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_gametype, "cg_gametype", "0", CVAR_ROM},
    {&cg_svFps, "sv_fps", "40", CVAR_ROM},
    {&cg_comMaxfps, "com_maxfps", "500", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", ""},

    {&cg_announcerLastStandingVO, "cg_announcerLastStandingVO", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_announcerLeadsVO, "cg_announcerLeadsVO", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_announcerRewardsVO, "cg_announcerRewardsVO", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_announcerTiesVO, "cg_announcerTiesVO", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},

    {&s_announcerVolume, "s_announcerVolume", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&s_killBeepVolume, "s_killBeepVolume", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "4"},
    {&s_hitBeepVolume, "s_hitBeepVolume", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "2"},
    {&s_damageSoundVolume, "s_damageSoundVolume", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "2"},
    {&s_playSoundVolume, "s_playSoundVolume", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_ARCHIVE, "0", "2"},
    {&s_ownJumpVolume, "s_ownJumpVolume", "1", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "1"},
    {&s_ownPainVolume, "s_ownPainVolume", "1", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "1"},
    {&cg_ownWeaponSounds, "cg_ownWeaponSounds", "0", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "1"},
    {&cg_forceEnemySounds, "cg_forceEnemySounds", "", CVAR_USERSAVE | CVAR_ARCHIVE},

    {&cg_weaponConfig, "cg_weaponConfig", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_g, "cg_weaponConfig_g", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_mg, "cg_weaponConfig_mg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_sg, "cg_weaponConfig_sg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_gl, "cg_weaponConfig_gl", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_rl, "cg_weaponConfig_rl", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_lg, "cg_weaponConfig_lg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_rg, "cg_weaponConfig_rg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_pg, "cg_weaponConfig_pg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_bfg, "cg_weaponConfig_bfg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_gh, "cg_weaponConfig_gh", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_ng, "cg_weaponConfig_ng", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_pl, "cg_weaponConfig_pl", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_cg, "cg_weaponConfig_cg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponConfig_hmg, "cg_weaponConfig_hmg", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig, "cg_modeConfig", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_ffa, "cg_modeConfig_ffa", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_duel, "cg_modeConfig_duel", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_race, "cg_modeConfig_race", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_tdm, "cg_modeConfig_tdm", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_ca, "cg_modeConfig_ca", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_ctf, "cg_modeConfig_ctf", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_1f, "cg_modeConfig_1f", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_ob, "cg_modeConfig_ob", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_har, "cg_modeConfig_har", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_ft, "cg_modeConfig_ft", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_dom, "cg_modeConfig_dom", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_ad, "cg_modeConfig_ad", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_modeConfig_rr, "cg_modeConfig_rr", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamConfig_free, "cg_teamConfig_free", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamConfig_red, "cg_teamConfig_red", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamConfig_blue, "cg_teamConfig_blue", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_teamConfig_spec, "cg_teamConfig_spec", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_weaponColor_grenade, "cg_weaponColor_grenade", "0x007000FF", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_grenadeOwnerColor, "cg_grenadeOwnerColor", "0", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_weaponPrimary, "cg_weaponPrimary", "", CVAR_ROM},

    {&cg_drawDemoHUD, "cg_drawDemoHUD", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawVersion, "cg_drawVersion", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_freecam, "cg_freecam", "0", 0, "0", "1"},
    {&cl_benchmark, "cl_benchmark", "0", CVAR_ROM, NULL, NULL},
    {&cl_benchmarkLabel, "cl_benchmarkLabel", "", CVAR_ROM, NULL, NULL},
    {&cg_followKiller, "cg_followKiller", "0", CVAR_VM_CREATED, "0", "1"},
    {&cg_followPowerup, "cg_followPowerup", "0", CVAR_VM_CREATED, "0", "2"},
    {&cg_specDuelHealthArmor, "cg_specDuelHealthArmor", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "3"},
    {&cg_specDuelHealthColor, "cg_specDuelHealthColor", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_keepSpec, "cg_keepSpec", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_specAutoFollow, "cg_specAutoFollow", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_specFov, "cg_specFov", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_specCrosshair, "cg_specCrosshair", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_specItemTimers, "cg_specItemTimers", "7", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "15"},
    {&cg_specItemTimersSize, "cg_specItemTimersSize", "0.24", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.12", "0.35"},
    {&cg_specItemTimersX, "cg_specItemTimersX", "10", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "640"},
    {&cg_specItemTimersY, "cg_specItemTimersY", "200", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "480"},
    {&cg_specNames, "cg_specNames", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_specTeamVitals, "cg_specTeamVitals", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_specTeamVitalsHealthColor, "cg_specTeamVitalsHealthColor", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_specTeamVitalsWidth, "cg_specTeamVitalsWidth", "100", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "60", "120"},
    {&cg_specTeamVitalsY, "cg_specTeamVitalsY", "85", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "480"},

    {&cg_chatMaxRepeats, "cg_chatMaxRepeats", "0", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "10"},
    {&cg_chatWidth, "cg_chatWidth", "0", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "640"},
    {&cg_chatHistoryLength, "cg_chatHistoryLength", "6", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "24"},
    {&cg_complaintWarning, "cg_complaintWarning", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawCrosshairTeamHealthSize, "cg_drawCrosshairTeamHealthSize", "0.12", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.10", "0.26"},
    {&cg_drawInputCmdsSize, "cg_drawInputCmdsSize", "24", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "16", "200"},
    {&cg_drawInputCmdsX, "cg_drawInputCmdsX", "320", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "640"},
    {&cg_drawInputCmdsY, "cg_drawInputCmdsY", "240", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "480"},
    {&cg_drawSprites, "cg_drawSprites", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawSpriteSelf, "cg_drawSpriteSelf", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_enemyCrosshairNames, "cg_enemyCrosshairNames", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_enemyCrosshairNamesOpacity, "cg_enemyCrosshairNamesOpacity", "0.75", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lowAmmoWeaponBarWarning, "cg_lowAmmoWeaponBarWarning", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_selfOnTeamOverlay, "cg_selfOnTeamOverlay", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_teammateCrosshairNames, "cg_teammateCrosshairNames", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_teammateCrosshairNamesOpacity, "cg_teammateCrosshairNamesOpacity", "0.75", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_teammateNames, "cg_teammateNames", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_useItemMessage, "cg_useItemMessage", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_useItemWarning, "cg_useItemWarning", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_voiceChatIndicator, "cg_voiceChatIndicator", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},

    {&cg_flagPOIs, "cg_flagPOIs", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_poiMaxSize, "cg_poiMaxSize", "0", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "480"},
    {&cg_poiMaxWidth, "cg_poiMaxWidth", "32.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "16.0", "32.0"},
    {&cg_poiMinWidth, "cg_poiMinWidth", "16.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "2.0", "16.0"},
    {&cg_powerupPOIs, "cg_powerupPOIs", "2", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "2"},
    {&cg_teammatePOIs, "cg_teammatePOIs", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_teammatePOIsMaxWidth, "cg_teammatePOIsMaxWidth", "24.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "16.0", "32.0"},
    {&cg_teammatePOIsMinWidth, "cg_teammatePOIsMinWidth", "4.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "2.0", "16.0"},

    {&cg_smoke_SG, "cg_smoke_SG", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_smokeRadius_dust, "cg_smokeRadius_dust", "24", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "32"},
    {&cg_smokeRadius_flight, "cg_smokeRadius_flight", "8", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "16"},
    {&cg_smokeRadius_GL, "cg_smokeRadius_GL", "64", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "64"},
    {&cg_smokeRadius_haste, "cg_smokeRadius_haste", "8", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "16"},
    {&cg_smokeRadius_NG, "cg_smokeRadius_NG", "16", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "16"},
    {&cg_smokeRadius_RL, "cg_smokeRadius_RL", "32", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "32"},

    {&cg_blood, "cg_blood", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_drawDeadFriendTime, "cg_drawDeadFriendTime", "3000.0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0.0", "5000.0"},
    {&cg_drawHitFriendTime, "cg_drawHitFriendTime", "100", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "5000"},
    {&cg_forceBlueTeamModel, "cg_forceBlueTeamModel", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_forceDrawCrosshair, "cg_forceDrawCrosshair", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_forceEnemySkin, "cg_forceEnemySkin", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_fullbright, "cg_fullbright", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_forceEnemyWeaponColor, "cg_forceEnemyWeaponColor", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_forceRedTeamModel, "cg_forceRedTeamModel", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_forceTeamSkin, "cg_forceTeamSkin", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_forceTeamWeaponColor, "cg_forceTeamWeaponColor", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_lightningImpactCap, "cg_lightningImpactCap", "192", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "768"},
    {&cg_screenDamageAlpha, "cg_screenDamageAlpha", "200", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_screenDamageAlpha_Team, "cg_screenDamageAlpha_Team", "200", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_scalePlayerModelsToBB, "cg_scalePlayerModelsToBB", "1", CVAR_CHEAT},
    {&cg_ragdoll, "cg_ragdoll", "0", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0", "3"},
    {&cg_ragdollMax, "cg_ragdollMax", "16", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE | CVAR_CG_RANGE, "1", "64"},
    {&cg_ragdollGibLifetime, "cg_ragdollGibLifetime", "5000", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE | CVAR_CG_RANGE, "1000", "30000"},

    {&cg_autoAction, "cg_autoAction", "3", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_USERINFO | CVAR_ARCHIVE, "0", "3"},
    {&cg_autoProjectileNudge, "cg_autoProjectileNudge", "0", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_latchedHookOffset, "cg_latchedHookOffset", "1.0", CVAR_ROM},
    {&cg_overheadNamesScale, "cg_overheadNamesScale", "1", CVAR_USERSAVE | CVAR_ARCHIVE | CVAR_CG_RANGE, "0.5", "2"},
    {&cg_overheadNamesWidth, "cg_overheadNamesWidth", "75", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "50", "100"},
    {&cg_preferredStartingWeapons, "cg_preferredStartingWeapons", "", CVAR_USERSAVE | CVAR_REPLICATE | CVAR_ARCHIVE},
    {&cg_predictLocalRailshots, "cg_predictLocalRailshots", "1", 0},
    {&cg_projectileNudge, "cg_projectileNudge", "0", CVAR_CHEAT},

    {&cg_cameraSmartMode, "cg_cameraSmartMode", "0", CVAR_CHEAT},
    {&cg_cameraThirdPersonSmartMode, "cg_cameraThirdPersonSmartMode", "1", CVAR_CHEAT},
    {&cg_filter_angles, "cg_filter_angles", "0", 0},
    {&cg_stereoSeparation, "cg_stereoSeparation", "0.4", CVAR_ARCHIVE},

    {&cg_disableLoadout_bfg, "cg_disableLoadout_bfg", "0", CVAR_ROM},
    {&cg_disableLoadout_cg, "cg_disableLoadout_cg", "0", CVAR_ROM},
    {&cg_disableLoadout_gh, "cg_disableLoadout_gh", "0", CVAR_ROM},
    {&cg_disableLoadout_gl, "cg_disableLoadout_gl", "0", CVAR_ROM},
    {&cg_disableLoadout_gt, "cg_disableLoadout_g",  "0", CVAR_ROM},
    {&cg_disableLoadout_hmg, "cg_disableLoadout_hmg", "0", CVAR_ROM},
    {&cg_disableLoadout_lg, "cg_disableLoadout_lg", "0", CVAR_ROM},
    {&cg_disableLoadout_mg, "cg_disableLoadout_mg", "0", CVAR_ROM},
    {&cg_disableLoadout_ng, "cg_disableLoadout_ng", "0", CVAR_ROM},
    {&cg_disableLoadout_pg, "cg_disableLoadout_pg", "0", CVAR_ROM},
    {&cg_disableLoadout_pm, "cg_disableLoadout_pl", "0", CVAR_ROM},
    {&cg_disableLoadout_rg, "cg_disableLoadout_rg", "0", CVAR_ROM},
    {&cg_disableLoadout_rl, "cg_disableLoadout_rl", "0", CVAR_ROM},
    {&cg_disableLoadout_sg, "cg_disableLoadout_sg", "0", CVAR_ROM},

    {&cg_blueTeamName, "cg_blueTeamName", "", 0},
    {&cg_redTeamName, "cg_redTeamName", "", 0},
    {&cg_playerTeam, "cg_playerTeam", "", CVAR_ROM},

    {&cg_playVoiceChats, "cg_playVoiceChats", "0", CVAR_CHEAT},
    {&cg_showVoiceText, "cg_showVoiceText", "0", CVAR_CHEAT},

    {&cg_drawProfileImages, "cg_drawProfileImages", "1", CVAR_USERSAVE | CVAR_VM_CREATED | CVAR_REPLICATE | CVAR_ARCHIVE, "0", "1"},
    {&cg_ignoreMouseInput, "cg_ignoreMouseInput", "0", CVAR_ROM},
    {&cg_lastmsg, "cg_lastmsg", "", 0},
    {&cg_trackPlayer, "cg_trackPlayer", "-1", CVAR_CHEAT},
    {&cg_weaponPrimaryQueued, "cg_weaponPrimaryQueued", "", CVAR_TEMP},

    {&ui_endMapVotingDisabled, "ui_endMapVotingDisabled", "0", CVAR_ROM},
    {&ui_gameTypeVotingDisabled, "ui_gameTypeVotingDisabled", "0", CVAR_ROM},
    {&ui_intermission, "ui_intermission", "0", CVAR_ROM},
    {&ui_mainmenu, "ui_mainmenu", "1", CVAR_ROM},
    {&ui_mapVotingDisabled, "ui_mapVotingDisabled", "0", CVAR_ROM},
    {&ui_voteactive, "ui_voteactive", "0", CVAR_ROM},
    {&ui_votestring, "ui_votestring", "", CVAR_CHEAT},
    {&ui_warmup, "ui_warmup", "0", CVAR_ROM},

    {&g_skipTrainingEnable, "g_skipTrainingEnable", "0", 0},
    {&g_training, "g_training", "0", 0},

    {&cg_loadout, "cg_loadout", "0", CVAR_ROM},
    {&cg_spectating, "cg_spectating", "0", CVAR_ROM},

    {&cg_damageReport, "cg_damageReport", "1", CVAR_USERSAVE | CVAR_ARCHIVE},
};

static int cvarTableSize = ARRAY_LEN(cvarTable);

void CG_RegisterCvars(void) {
    int i;
    cvarTable_t* cv;
    char var[MAX_TOKEN_CHARS];

    for (i = 0, cv = cvarTable; i < cvarTableSize; i++, cv++) {
        if (cv->cvarFlags & CVAR_CG_RANGE) {
            trap_Cvar_RegisterRange(cv->vmCvar, cv->cvarName, cv->defaultString,
                                    cv->minString, cv->maxString, cv->cvarFlags);
        } else {
            trap_Cvar_Register(cv->vmCvar, cv->cvarName, cv->defaultString, cv->cvarFlags);
        }
    }

    trap_Cvar_Register(NULL, "cg_version", "1069 win-x86 May 25 2016 15:18:10", CVAR_ROM);

    trap_Cvar_Set("ui_voteactive", "0");

    trap_Cvar_VariableStringBuffer("sv_running", var, sizeof(var));
    cgs.localServer = atoi(var);

    trap_Cvar_Register(NULL, "model", DEFAULT_MODEL, CVAR_USERINFO | CVAR_ARCHIVE);
    trap_Cvar_Register(NULL, "headmodel", DEFAULT_MODEL, CVAR_USERINFO | CVAR_ARCHIVE);
}

#define HUD_CVARS 32

static struct {
    const char* name;
    int paint;
    char value[MAX_STRING_CHARS];
} hudCvars[HUD_CVARS];

static int hudPaint, hudPaints;

void CG_HudCvarsKeep(qboolean keep) {
    hudPaint = keep ? ++hudPaints : 0;
}

static void CG_HudCvarString(const char* name, char* buffer, int size) {
    int i, len;

    if (!hudPaint) {
        trap_Cvar_VariableStringBuffer(name, buffer, size);
        return;
    }
    i = ((size_t)name >> 2) % HUD_CVARS;
    if (hudCvars[i].name != name || hudCvars[i].paint != hudPaint) {
        hudCvars[i].name = name;
        hudCvars[i].paint = hudPaint;
        trap_Cvar_VariableStringBuffer(name, hudCvars[i].value, sizeof(hudCvars[i].value));
    }
    len = MIN((int)strlen(hudCvars[i].value), size - 1);
    memcpy(buffer, hudCvars[i].value, len);
    buffer[len] = '\0';
}

static int ownWeaponSounds;
static int enemySoundsModCount;

void CG_UpdateCvars(void) {
    static int seen = -1;
    int i, now;
    cvarTable_t* cv;

    now = trap_Cvar_Generation();
    if (now != seen) {
        seen = now;
        for (i = 0, cv = cvarTable; i < cvarTableSize; i++, cv++) {
            trap_Cvar_Update(cv->vmCvar);
        }
    }

    if (!cg.loading) {
        if (ownWeaponSounds != cg_ownWeaponSounds.integer) {
            ownWeaponSounds = cg_ownWeaponSounds.integer;
            CG_RegisterOwnWeaponSounds();
        }
        if (enemySoundsModCount != cg_forceEnemySounds.modificationCount) {
            enemySoundsModCount = cg_forceEnemySounds.modificationCount;
            CG_RegisterEnemySounds();
        }
        if (cg_forceModelModCounts[0] != cg_forceTeamModel.modificationCount ||
            cg_forceModelModCounts[1] != cg_forceTeamSkin.modificationCount ||
            cg_forceModelModCounts[2] != cg_forceEnemyModel.modificationCount ||
            cg_forceModelModCounts[3] != cg_forceEnemySkin.modificationCount ||
            cg_forceModelModCounts[4] != cg_forceRedTeamModel.modificationCount ||
            cg_forceModelModCounts[5] != cg_forceBlueTeamModel.modificationCount ||
            cg_forceModelModCounts[6] != cg_fullbright.modificationCount) {
            cg_forceModelModCounts[0] = cg_forceTeamModel.modificationCount;
            cg_forceModelModCounts[1] = cg_forceTeamSkin.modificationCount;
            cg_forceModelModCounts[2] = cg_forceEnemyModel.modificationCount;
            cg_forceModelModCounts[3] = cg_forceEnemySkin.modificationCount;
            cg_forceModelModCounts[4] = cg_forceRedTeamModel.modificationCount;
            cg_forceModelModCounts[5] = cg_forceBlueTeamModel.modificationCount;
            cg_forceModelModCounts[6] = cg_fullbright.modificationCount;
            CG_NewClientInfo(cg.clientNum);
        }
        if (cg_hudFilesModCount != cg_hudFiles.modificationCount) {
            cg_hudFilesModCount = cg_hudFiles.modificationCount;
            if (Q_stricmp(cg_hudFiles.string[0] ? cg_hudFiles.string : "ui/hud.txt", cg_hudListFile)) {
                CG_LoadHud_f();
            }
        }
        if (cg_announcerModCount != cg_announcer.modificationCount) {
            CG_RegisterSounds();
            cg_announcerModCount = cg_announcer.modificationCount;
        }
    }
}

int CG_CrosshairPlayer(void) {
    if (cg.time > (cg.crosshairClientTime + 1000)) {
        return -1;
    }
    return cg.crosshairClientNum;
}

int CG_LastAttacker(void) {
    if (!cg.attackerTime) {
        return -1;
    }
    return cg.snap->ps.persistant[PERS_ATTACKER];
}

void CG_LastChatCommand(void) {
    char msg[256];

    cg.lastChatTime = cg.time + 3000;
    trap_Cvar_VariableStringBuffer("cg_lastmsg", msg, sizeof(msg));
    CG_AddChat(msg, 0, 0);
}

void CG_LastChatCommand2(void) {
    char msg[256];

    cg.lastChatTime2 = cg.time + 3000;
    trap_Cvar_VariableStringBuffer("cg_lastmsg", msg, sizeof(msg));
    CG_AddChat(msg, 0, 0);
}

void CG_SetKeyCatcher(void) {
    if (cg.keyCatcherActive == 0) {
        cg.keyCatcherActive = 1;
    }
}

void CG_ClearKeyCatcher(void) {
    if (cg.keyCatcherActive != 0) {
        cg.keyCatcherActive = 0;
    }
}

const char* CG_FormatRaceTime(int msec) {
    int absMsec = (msec < 0) ? -msec : msec;
    float seconds = (float)absMsec / 1000.0f;
    int minutes = (int)seconds / 60;
    float secs = seconds - (float)minutes * 60.0f;
    const char* pad = (secs < 10.0f) ? "0" : "";
    const char* sign = (msec < 0) ? "-" : "";

    return va("%s%d:%s%.03f", sign, minutes, pad, (double)secs);
}

void CG_CacheCountryFlags(void) {
    fileHandle_t f;
    int len;
    char buf[4096];
    char code[32 + 1024];
    char* p;
    int i;

    code[0] = '\0';

    trap_R_RegisterShaderNoMip("ui/assets/flags/none.tga");

    len = trap_FS_FOpenFile("ui/country.txt", &f, FS_READ);
    if (len <= 0) {
        Com_Printf("ERROR: CG_CacheCountryFlags: %s too small\n", "ui/country.txt");
        return;
    }
    if (len >= (int)sizeof(buf)) {
        Com_Printf("ERROR: CG_CacheCountryFlags: %s too large. Size is %d, limit is %d\n",
                   "ui/country.txt", len, (int)sizeof(buf));
        return;
    }

    trap_FS_Read(buf, len, f);
    buf[len] = '\0';
    trap_FS_FCloseFile(f);

    p = code;
    for (i = 0; i < len; i++) {
        char c = buf[i];
        if (c == '\r' || c == '\t' || c == ' ') {
            continue;
        }
        if (c == '\n') {
            *p = '\0';
            if (code[0] != '\0') {
                Com_sprintf(code + 32, 1024, "ui/assets/flags/%s.tga", code);
                trap_R_RegisterShaderNoMip(code + 32);
            }
            code[0] = '\0';
            p = code;
        } else {
            *p++ = c;
        }
    }
}

qhandle_t CG_CountryFlagShader(const char* country) {
    qhandle_t h = 0;

    if (country && country[0]) {
        h = trap_R_RegisterShaderNoMip(va("ui/assets/flags/%s.tga", country));
    }
    if (!h) {
        h = trap_R_RegisterShaderNoMip("ui/assets/flags/none.tga");
    }
    return h;
}

void CG_RaceInit(int fullReset) {
    if (cgs.gametype != GT_RACE) {
        return;
    }

    cg.race.active = qfalse;
    cg.race.startTime = 0;
    cg.race.currentCheckPoint = 0;
    cg.race.nextCheckpointEnt = -1;
    cg.race.nextNextCheckpointEnt = -1;
    cg.race.checkpointDiff = 0;
    cg.race.hasDiff = qfalse;
    cg.race.checkpointsPassed = 0;
    if (fullReset == 1) {
        cg.race.lastTime = 0;
        cg.race.bestTime = 0;
    }

    trap_SendClientCommand("raceinit");
}

int CG_RaceCheckpointsLeft(void) {
    return atoi(CG_ConfigString(CS_RACE_POINTS)) - cg.race.checkpointsPassed;
}

qboolean CG_LocalPlayerLeads(void) {
    int rank;
    int team;

    if (cg.snap->ps.persistant[PERS_TEAM] == TEAM_SPECTATOR) {
        return qfalse;
    }

    if (cgs.gametype >= GT_FFA && (cgs.gametype <= GT_RACE || cgs.gametype == GT_RR)) {
        rank = cg.snap->ps.persistant[PERS_RANK];
        if (rank & RANK_TIED_FLAG) {
            return qfalse;
        }
        return rank == 0;
    }

    team = cgs.clientinfo[cg.snap->ps.clientNum].team;
    if (team == TEAM_RED) {
        return cgs.scores1 >= cgs.scores2;
    }
    if (team == TEAM_BLUE) {
        return cgs.scores2 > cgs.scores1;
    }
    return qfalse;
}

int CG_GetOvertimeCount(void) {
    int timeUsed;
    int elapsed;
    int overtimeCount;
    int i;

    timeUsed = cgs.freezeEnd;
    if (timeUsed == 0) {
        timeUsed = cg.time;
    }

    elapsed = (timeUsed - cgs.levelStartTime - cgs.timelimit * 60000) / 1000;

    if (elapsed <= 0) {
        return 0;
    }

    overtimeCount = 1;
    for (i = 1; i <= elapsed; i++) {
        if (cgs.timelimit_overtime != 0 && (i % cgs.timelimit_overtime) == 0) {
            overtimeCount++;
        }
    }
    return overtimeCount;
}

typedef struct {
    const char* filename;
    const char* displayName;
} mapTranslation_t;

static const mapTranslation_t mapTranslations[] = {
    { "qzca1", "asylum" },
    { "qzca2", "trinity" },
    { "qzca3", "quarantine" },
    { "qzctf1", "duelingkeeps" },
    { "qzctf2", "troubledwaters" },
    { "qzctf3", "stronghold" },
    { "qzctf4", "spacectf" },
    { "qzctf5", "falloutbunker" },
    { "qzctf6", "beyondreality" },
    { "qzctf7", "ironworks" },
    { "qzctf8", "siberia" },
    { "qzctf9", "bloodlust" },
    { "qzctf10", "courtyard" },
    { "qzdm1", "arenagate" },
    { "qzdm2", "spillway" },
    { "qzdm3", "hearth" },
    { "qzdm4", "eviscerated" },
    { "qzdm5", "forgotten" },
    { "qzdm6", "campgrounds" },
    { "qzdm7", "retribution" },
    { "qzdm8", "brimstoneabbey" },
    { "qzdm9", "heroskeep" },
    { "qzdm10", "namelessplace" },
    { "qzdm11", "chemicalreaction" },
    { "qzdm12", "dredwerkz" },
    { "qzdm13", "lostworld" },
    { "qzdm14", "grimdungeons" },
    { "qzdm15", "demonkeep" },
    { "qzdm16", "cobaltstation" },
    { "qzdm17", "longestyard" },
    { "qzdm18", "spacechamber" },
    { "qzdm19", "terminalheights" },
    { "qzdm20", "hiddenfortress" },
    { "qzteam1", "basesiege" },
    { "qzteam2", "falloutbunker" },
    { "qzteam3", "innersanctums" },
    { "qzteam4", "scornforge" },
    { "qzteam6", "vortexportal" },
    { "qzteam7", "rebound" },
    { "qztourney1", "powerstation" },
    { "qztourney2", "provinggrounds" },
    { "qztourney3", "hellsgate" },
    { "qztourney4", "verticalvengeance" },
    { "qztourney5", "hellsgateredux" },
    { "qztourney6", "almostlost" },
    { "qztourney7", "furiousheights" },
    { "qztourney8", "sacellum" },
    { "qztourney9", "houseofdecay" },
    { "ztntourney1", "bloodrun" },
};

const char* CG_TranslateMapName(const char* mapname) {
    int i;

    if (!mapname) {
        return NULL;
    }

    for (i = 0; i < (int)ARRAY_LEN(mapTranslations); i++) {
        if (mapTranslations[i].filename &&
            !Q_stricmpn(mapname, mapTranslations[i].filename, strlen(mapname))) {
            return mapTranslations[i].displayName;
        }
    }
    return mapname;
}

void QDECL CG_Printf(const char* msg, ...) {
    va_list argptr;
    char text[1024];

    va_start(argptr, msg);
    Q_vsnprintf(text, sizeof(text), msg, argptr);
    va_end(argptr);

    trap_Print(text);
}

void QDECL CG_Error(const char* msg, ...) {
    va_list argptr;
    char text[1024];

    va_start(argptr, msg);
    Q_vsnprintf(text, sizeof(text), msg, argptr);
    va_end(argptr);

    trap_Error(text);
}

void QDECL Com_Error(int level, const char* error, ...) {
    va_list argptr;
    char text[1024];

    va_start(argptr, error);
    Q_vsnprintf(text, sizeof(text), error, argptr);
    va_end(argptr);

    trap_Error(text);
}

void QDECL Com_Printf(const char* msg, ...) {
    va_list argptr;
    char text[1024];

    va_start(argptr, msg);
    Q_vsnprintf(text, sizeof(text), msg, argptr);
    va_end(argptr);

    trap_Print(text);
}

const char* CG_Argv(int arg) {
    static char buffer[MAX_STRING_CHARS];

    trap_Argv(arg, buffer, sizeof(buffer));

    return buffer;
}

void CG_SafeFileName(const char* in, char* out, int size, qboolean folders) {
    int n = 0;

    for (; *in && n < size - 1; in++) {
        char c = *in;
        char last = n ? out[n - 1] : '/';

        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            (c == '.' && last != '.' && last != '/') || (c == '/' && folders && last != '/' && last != '.')) {
            out[n++] = c;
        }
    }
    while (n && (out[n - 1] == '.' || out[n - 1] == '/')) {
        n--;
    }
    out[n] = '\0';
}

static const char* CG_AnnouncerSound(const char* name) {
    const char* voice;
    const char* path;
    fileHandle_t f;

    switch (cg_announcer.integer) {
        case 2:
            voice = "vo_evil";
            break;
        case 3:
            voice = "vo_female";
            break;
        case 4:
            if (trap_FS_FOpenFile("sound/vo_classic/silence.wav", &f, FS_READ) <= 0) {
                voice = "vo";
                break;
            }
            trap_FS_FCloseFile(f);
            path = va("sound/vo_classic/%s", name);
            if (trap_FS_FOpenFile(path, &f, FS_READ) <= 0) {
                return "sound/vo_classic/silence.wav";
            }
            trap_FS_FCloseFile(f);
            return path;
        case 5:
            path = va("sound/vo_quake3/%s", name);
            if (trap_FS_FOpenFile(path, &f, FS_READ) <= 0) {
                voice = "vo";
                break;
            }
            trap_FS_FCloseFile(f);
            return path;
        default:
            voice = "vo";
            if (cg_announcer.integer != 1) {
                trap_Cvar_Set("cg_announcer", "1");
                trap_Cvar_Update(&cg_announcer);
            }
            break;
    }
    return va("sound/%s/%s", voice, name);
}

static void CG_RegisterSounds(void) {
    int i;
    int gorePack;
    char name[MAX_QPATH];
    char fileList[1024];
    const char* soundName;

    gorePack = trap_FS_GetFileList("dlc_gibs", "", fileList, sizeof(fileList));

    cgs.media.voDefaultSound = trap_S_RegisterSound("sound/misc/vo_default.ogg", qfalse);
    cgs.media.voEvilSound = trap_S_RegisterSound("sound/misc/vo_evil.ogg", qfalse);
    cgs.media.voFemaleSound = trap_S_RegisterSound("sound/misc/vo_female.ogg", qfalse);
    cgs.media.oneMinuteSound = trap_S_RegisterSound(CG_AnnouncerSound("1_minute.ogg"), qfalse);
    cgs.media.fiveMinuteSound = trap_S_RegisterSound(CG_AnnouncerSound("5_minute.ogg"), qfalse);
    cgs.media.suddenDeathSound = trap_S_RegisterSound(CG_AnnouncerSound("sudden_death.ogg"), qfalse);
    cgs.media.overtimeVoSound = trap_S_RegisterSound(CG_AnnouncerSound("overtime.ogg"), qfalse);
    cgs.media.oneFragSound = trap_S_RegisterSound(CG_AnnouncerSound("1_frag.ogg"), qfalse);
    cgs.media.twoFragSound = trap_S_RegisterSound(CG_AnnouncerSound("2_frags.ogg"), qfalse);
    cgs.media.threeFragSound = trap_S_RegisterSound(CG_AnnouncerSound("3_frags.ogg"), qfalse);
    cgs.media.count3Sound = trap_S_RegisterSound(CG_AnnouncerSound("three.ogg"), qfalse);
    cgs.media.count2Sound = trap_S_RegisterSound(CG_AnnouncerSound("two.ogg"), qfalse);
    cgs.media.count1Sound = trap_S_RegisterSound(CG_AnnouncerSound("one.ogg"), qfalse);
    cgs.media.countFightSound = trap_S_RegisterSound(CG_AnnouncerSound("fight.ogg"), qfalse);
    cgs.media.countPrepareSound = trap_S_RegisterSound(CG_AnnouncerSound("prepare_to_fight.ogg"), qfalse);
    cgs.media.klaxon1Sound = trap_S_RegisterSound("sound/world/klaxon1.ogg", qfalse);
    cgs.media.klaxon2Sound = trap_S_RegisterSound("sound/world/klaxon2.ogg", qfalse);
    cgs.media.buzzerSound = trap_S_RegisterSound("sound/world/buzzer.ogg", qfalse);
    cgs.media.doorGoldSound = trap_S_RegisterSound("sound/movers/doors/door_gold.wav", qfalse);
    cgs.media.doorSilverSound = trap_S_RegisterSound("sound/movers/doors/door_silver.wav", qfalse);

    if (cgs.gametype == GT_RACE) {
        cgs.media.goSound = trap_S_RegisterSound(CG_AnnouncerSound("go.ogg"), qfalse);
        cgs.media.newHighScoreSound = trap_S_RegisterSound(CG_AnnouncerSound("new_high_score.ogg"), qfalse);
    }

    if (cgs.gametype > GT_RACE) {
        cgs.media.hitTeamSound = trap_S_RegisterSound("sound/feedback/hit_teammate.ogg", qfalse);
        cgs.media.returnYourTeamSound = trap_S_RegisterSound("sound/teamplay/flagreturn_yourteam.ogg", qfalse);
        cgs.media.returnOpponentSound = trap_S_RegisterSound("sound/teamplay/flagreturn_opponent.ogg", qfalse);
        cgs.media.countPrepareTeamSound = trap_S_RegisterSound(CG_AnnouncerSound("prepare_your_team.ogg"), qfalse);
        cgs.media.redLeadsSound = trap_S_RegisterSound(CG_AnnouncerSound("red_leads.ogg"), qfalse);
        cgs.media.blueLeadsSound = trap_S_RegisterSound(CG_AnnouncerSound("blue_leads.ogg"), qfalse);
        cgs.media.teamsTiedSound = trap_S_RegisterSound(CG_AnnouncerSound("teams_tied.ogg"), qfalse);
        cgs.media.redScoredSound = trap_S_RegisterSound(CG_AnnouncerSound("red_scores.ogg"), qfalse);
        cgs.media.blueScoredSound = trap_S_RegisterSound(CG_AnnouncerSound("blue_scores.ogg"), qfalse);
        cgs.media.yourTeamScoredSound = trap_S_RegisterSound(CG_AnnouncerSound("your_team_scores.ogg"), qfalse);
        cgs.media.enemyScoredSound = trap_S_RegisterSound(CG_AnnouncerSound("enemy_scores.ogg"), qfalse);
        cgs.media.blueWinsSound = trap_S_RegisterSound(CG_AnnouncerSound("blue_wins.ogg"), qfalse);
        cgs.media.redWinsSound = trap_S_RegisterSound(CG_AnnouncerSound("red_wins.ogg"), qfalse);
    }

    if (BG_IsRoundBasedGameType(cgs.gametype)) {
        cgs.media.thirtySecondWarningSound = trap_S_RegisterSound(CG_AnnouncerSound("30_second_warning.ogg"), qfalse);
        cgs.media.roundBeginsInSound = trap_S_RegisterSound(CG_AnnouncerSound("round_begins_in.ogg"), qfalse);
        cgs.media.redWinsRoundSound = trap_S_RegisterSound(CG_AnnouncerSound("red_wins_round.ogg"), qfalse);
        cgs.media.blueWinsRoundSound = trap_S_RegisterSound(CG_AnnouncerSound("blue_wins_round.ogg"), qfalse);
        cgs.media.roundDrawSound = trap_S_RegisterSound(CG_AnnouncerSound("round_draw.ogg"), qfalse);
        cgs.media.roundOverSound = trap_S_RegisterSound(CG_AnnouncerSound("round_over.ogg"), qfalse);
        cgs.media.survivorSound = trap_S_RegisterSound("sound/feedback/survivor_01.ogg", qfalse);
        cgs.media.lastStandingSound = trap_S_RegisterSound(CG_AnnouncerSound("last_standing.ogg"), qfalse);
    }

    switch (cgs.gametype) {
        case GT_CTF:
        case GT_1FCTF:
        case GT_OBELISK:
        case GT_HARVESTER:
        case GT_DOMINATION:
        case GT_AD:
            cgs.media.captureAwardSound = trap_S_RegisterSound("sound/teamplay/flagcapture_yourteam.ogg", qfalse);
            cgs.media.captureYourTeamSound = trap_S_RegisterSound("sound/teamplay/flagcapture_yourteam.ogg", qfalse);
            cgs.media.captureOpponentSound = trap_S_RegisterSound("sound/teamplay/flagcapture_opponent.ogg", qfalse);
            cgs.media.returnYourTeamSound = trap_S_RegisterSound("sound/teamplay/flagreturn_yourteam.ogg", qfalse);
            cgs.media.returnOpponentSound = trap_S_RegisterSound("sound/teamplay/flagreturn_opponent.ogg", qfalse);
            cgs.media.takenYourTeamSound = trap_S_RegisterSound("sound/teamplay/flagtaken_yourteam.ogg", qfalse);
            cgs.media.takenOpponentSound = trap_S_RegisterSound("sound/teamplay/flagtaken_opponent.ogg", qfalse);

            if (cgs.gametype == GT_DOMINATION) {
                cgs.media.pointNeutralizedSound = trap_S_RegisterSound("sound/teamplay/flagreturn_opponent.ogg", qfalse);
                cgs.media.pointHumSound = trap_S_RegisterSound("sound/ambient/loop_elec_hum_01_short.ogg", qfalse);
                cgs.media.pointCapturedSounds[0] = trap_S_RegisterSound("sound/teamplay/flagcapture_yourteam.ogg", qfalse);
                cgs.media.pointCapturedSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("a_captured.ogg"), qfalse);
                cgs.media.pointCapturedSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("b_captured.ogg"), qfalse);
                cgs.media.pointCapturedSounds[3] = trap_S_RegisterSound(CG_AnnouncerSound("c_captured.ogg"), qfalse);
                cgs.media.pointCapturedSounds[4] = trap_S_RegisterSound(CG_AnnouncerSound("d_captured.ogg"), qfalse);
                cgs.media.pointCapturedSounds[5] = trap_S_RegisterSound(CG_AnnouncerSound("e_captured.ogg"), qfalse);
                cgs.media.pointLostSounds[0] = trap_S_RegisterSound("sound/teamplay/flagcapture_opponent.ogg", qfalse);
                cgs.media.pointLostSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("a_lost.ogg"), qfalse);
                cgs.media.pointLostSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("b_lost.ogg"), qfalse);
                cgs.media.pointLostSounds[3] = trap_S_RegisterSound(CG_AnnouncerSound("c_lost.ogg"), qfalse);
                cgs.media.pointLostSounds[4] = trap_S_RegisterSound(CG_AnnouncerSound("d_lost.ogg"), qfalse);
                cgs.media.pointLostSounds[5] = trap_S_RegisterSound(CG_AnnouncerSound("e_lost.ogg"), qfalse);
            }

            if (cgs.gametype == GT_CTF || cgs.gametype == GT_AD) {
                cgs.media.blueFlagTakenSound = trap_S_RegisterSound(CG_AnnouncerSound("blue_flag_taken.ogg"), qfalse);
                cgs.media.blueFlagReturnedSound = trap_S_RegisterSound(CG_AnnouncerSound("blue_flag_returned.ogg"), qfalse);
                cgs.media.redFlagTakenSound = trap_S_RegisterSound(CG_AnnouncerSound("red_flag_taken.ogg"), qfalse);
                cgs.media.redFlagReturnedSound = trap_S_RegisterSound(CG_AnnouncerSound("red_flag_returned.ogg"), qfalse);
                cgs.media.yourFlagReturnedSound = trap_S_RegisterSound(CG_AnnouncerSound("your_flag_returned.ogg"), qfalse);
                cgs.media.enemyFlagReturnedSound = trap_S_RegisterSound(CG_AnnouncerSound("enemy_flag_returned.ogg"), qfalse);
                cgs.media.enemyTookYourFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("your_flag_taken.ogg"), qfalse);
                cgs.media.yourTeamTookEnemyFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("enemy_flag_taken.ogg"), qfalse);
                cgs.media.enemyTookTheFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("the_enemy_has_flag.ogg"), qfalse);
                cgs.media.yourTeamTookTheFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("your_team_has_flag.ogg"), qfalse);
            }

            if (cgs.gametype == GT_1FCTF || cgs.gametype == GT_CTF || cgs.gametype == GT_AD) {
                cgs.media.youHaveFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("you_have_flag.ogg"), qfalse);
                cgs.media.holyShitSound = trap_S_RegisterSound(CG_AnnouncerSound("holy_shit.ogg"), qfalse);
            }

            if (cgs.gametype == GT_OBELISK) {
                cgs.media.obeliskHitSound1 = trap_S_RegisterSound("sound/items/obelisk_hit_01.ogg", qfalse);
                cgs.media.obeliskHitSound2 = trap_S_RegisterSound("sound/items/obelisk_hit_02.ogg", qfalse);
                cgs.media.obeliskHitSound3 = trap_S_RegisterSound("sound/items/obelisk_hit_03.ogg", qfalse);
                cgs.media.obeliskRespawnSound = trap_S_RegisterSound("sound/items/obelisk_respawn.ogg", qfalse);
                cgs.media.yourBaseIsUnderAttackSound = trap_S_RegisterSound(CG_AnnouncerSound("base_attack.ogg"), qfalse);
            }

            if (cgs.gametype == GT_AD) {
                cgs.media.attackTheFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("attack_the_flag.ogg"), qfalse);
                cgs.media.defendTheFlagSound = trap_S_RegisterSound(CG_AnnouncerSound("defend_the_flag.ogg"), qfalse);
            }
            break;

        default:
            break;
    }

    if (cgs.gametype == GT_RR) {
        cgs.media.biteSound = trap_S_RegisterSound(CG_AnnouncerSound("bite.ogg"), qfalse);
        cgs.media.infectedSound = trap_S_RegisterSound(CG_AnnouncerSound("infected.ogg"), qfalse);
        cgs.media.nightmareSound = trap_S_RegisterSound("sound/misc/nightmare.wav", qfalse);
        cgs.media.kamikazeRespawnSound = trap_S_RegisterSound("sound/items/kamikazerespawn.wav", qfalse);
    }

    cgs.media.tracerSound = trap_S_RegisterSound("sound/weapons/machinegun/buletby1.ogg", qfalse);
    cgs.media.selectSound = trap_S_RegisterSound("sound/weapons/change.ogg", qfalse);
    cgs.media.wearOffSound = trap_S_RegisterSound("sound/items/wearoff.ogg", qfalse);
    cgs.media.useNothingSound = trap_S_RegisterSound("sound/items/use_nothing.ogg", qfalse);
    cgs.media.electroGibSound[0] = trap_S_RegisterSound("sound/misc/electrogib_01.ogg", qfalse);
    cgs.media.electroGibSound[1] = trap_S_RegisterSound("sound/misc/electrogib_02.ogg", qfalse);
    cgs.media.electroGibSound[2] = trap_S_RegisterSound("sound/misc/electrogib_03.ogg", qfalse);
    cgs.media.electroGibSound[3] = trap_S_RegisterSound("sound/misc/electrogib_04.ogg", qfalse);
    cgs.media.electroGibBounceSound[0] = trap_S_RegisterSound("sound/misc/electrogib_bounce_01.ogg", qfalse);
    cgs.media.electroGibBounceSound[1] = trap_S_RegisterSound("sound/misc/electrogib_bounce_02.ogg", qfalse);
    cgs.media.electroGibBounceSound[2] = trap_S_RegisterSound("sound/misc/electrogib_bounce_03.ogg", qfalse);
    cgs.media.electroGibBounceSound[3] = trap_S_RegisterSound("sound/misc/electrogib_bounce_04.ogg", qfalse);
    cgs.media.electroGibBounceSound[4] = trap_S_RegisterSound("sound/misc/electrogib_bounce_05.ogg", qfalse);

    if (gorePack > 0) {
        cgs.media.gibSound = trap_S_RegisterSound("dlc_gibs/gibsplt1.ogg", qfalse);
        cgs.media.gibBounce1Sound = trap_S_RegisterSound("dlc_gibs/gibimp1.ogg", qfalse);
        cgs.media.gibBounce2Sound = trap_S_RegisterSound("dlc_gibs/gibimp2.ogg", qfalse);
        cgs.media.gibBounce3Sound = trap_S_RegisterSound("dlc_gibs/gibimp3.ogg", qfalse);
        cgs.media.invulnerabilityJuicedSound = trap_S_RegisterSound("dlc_gibs/invul_juiced.ogg", qfalse);
    }

    cgs.media.useInvulnerabilitySound = trap_S_RegisterSound("sound/items/invul_activate.ogg", qfalse);
    cgs.media.invulnerabilityImpactSound1 = trap_S_RegisterSound("sound/items/invul_impact_01.ogg", qfalse);
    cgs.media.invulnerabilityImpactSound2 = trap_S_RegisterSound("sound/items/invul_impact_02.ogg", qfalse);
    cgs.media.invulnerabilityImpactSound3 = trap_S_RegisterSound("sound/items/invul_impact_03.ogg", qfalse);
    cgs.media.teleInSound = trap_S_RegisterSound("sound/world/telein.ogg", qfalse);
    cgs.media.teleOutSound = trap_S_RegisterSound("sound/world/teleout.ogg", qfalse);
    cgs.media.respawnSound = trap_S_RegisterSound("sound/items/respawn1.ogg", qfalse);
    cgs.media.lowAmmoSound = trap_S_RegisterSound("sound/weapons/lowammo.ogg", qfalse);
    cgs.media.noAmmoSound = trap_S_RegisterSound("sound/weapons/noammo.ogg", qfalse);
    cgs.media.talkSound = trap_S_RegisterSound("sound/player/talk.ogg", qfalse);
    cgs.media.landSound = trap_S_RegisterSound("sound/player/land1.ogg", qfalse);

    cgs.media.hitSounds[0] = trap_S_RegisterSound("sound/feedback/hit0.ogg", qfalse);
    cgs.media.hitSounds[1] = trap_S_RegisterSound("sound/feedback/hit1.ogg", qfalse);
    cgs.media.hitSounds[2] = trap_S_RegisterSound("sound/feedback/hit2.ogg", qfalse);
    cgs.media.hitSounds[3] = trap_S_RegisterSound("sound/feedback/hit3.ogg", qfalse);
    {
        static const char* const ospHitSets[3][4] = {
            {"sound/feedback/hit25.wav", "sound/feedback/hit50.wav", "sound/feedback/hit75.wav",
             "sound/feedback/hit100.wav"},
            {"sound/feedback/hit25QC.wav", "sound/feedback/hit50QC.wav", "sound/feedback/hit75QC.wav",
             "sound/feedback/hit100QC.wav"},
            {"sound/feedback/damage_qc25.wav", "sound/feedback/damage_qc50.wav",
             "sound/feedback/damage_qc75.wav", "sound/feedback/damage_qc100.wav"},
        };
        int s, d;

        for (s = 0; s < 3; s++) {
            for (d = 0; d < 4; d++) {
                cgs.media.ospHitSounds[s][d] = trap_S_RegisterSound(ospHitSets[s][d], qfalse);
            }
        }
        for (d = 0; d < 4; d++) {
            cgs.media.gotDamageSounds[d] = cgs.media.ospHitSounds[2][d];
        }
    }
    for (i = 0; i < NUM_KILL_BEEPS; i++) {
        cgs.media.killBeepSounds[i] = trap_S_RegisterSound(bg_killBeepSounds[i], qfalse);
    }

    cgs.media.watrInSound = trap_S_RegisterSound("sound/player/watr_in.ogg", qfalse);
    cgs.media.watrOutSound = trap_S_RegisterSound("sound/player/watr_out.ogg", qfalse);
    cgs.media.watrUnSound = trap_S_RegisterSound("sound/player/watr_un.ogg", qfalse);
    cgs.media.jumpPadSound = trap_S_RegisterSound("sound/world/jumppad.ogg", qfalse);

    cgs.media.impressiveSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("impressive1.ogg"), qfalse);
    cgs.media.impressiveSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("impressive2.ogg"), qfalse);
    cgs.media.impressiveSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("impressive3.ogg"), qfalse);
    cgs.media.excellentSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("excellent1.ogg"), qfalse);
    cgs.media.excellentSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("excellent2.ogg"), qfalse);
    cgs.media.excellentSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("excellent3.ogg"), qfalse);
    cgs.media.deniedSound = trap_S_RegisterSound(CG_AnnouncerSound("denied.ogg"), qfalse);
    cgs.media.perfectSound = trap_S_RegisterSound(CG_AnnouncerSound("perfect.ogg"), qfalse);
    cgs.media.humiliationSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("humiliation1.ogg"), qfalse);
    cgs.media.humiliationSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("humiliation2.ogg"), qfalse);
    cgs.media.humiliationSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("humiliation3.ogg"), qfalse);
    cgs.media.assistSound = trap_S_RegisterSound(CG_AnnouncerSound("assist.ogg"), qfalse);
    cgs.media.defendSound = trap_S_RegisterSound(CG_AnnouncerSound("defense.ogg"), qfalse);
    cgs.media.comboKillSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("combokill1.ogg"), qfalse);
    cgs.media.comboKillSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("combokill2.ogg"), qfalse);
    cgs.media.comboKillSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("combokill3.ogg"), qfalse);
    cgs.media.rampageSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("rampage1.ogg"), qfalse);
    cgs.media.rampageSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("rampage2.ogg"), qfalse);
    cgs.media.rampageSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("rampage3.ogg"), qfalse);
    cgs.media.midAirSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("midair1.ogg"), qfalse);
    cgs.media.midAirSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("midair2.ogg"), qfalse);
    cgs.media.midAirSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("midair3.ogg"), qfalse);
    cgs.media.revengeSounds[0] = trap_S_RegisterSound(CG_AnnouncerSound("revenge1.ogg"), qfalse);
    cgs.media.revengeSounds[1] = trap_S_RegisterSound(CG_AnnouncerSound("revenge2.ogg"), qfalse);
    cgs.media.revengeSounds[2] = trap_S_RegisterSound(CG_AnnouncerSound("revenge3.ogg"), qfalse);
    cgs.media.firstFragSound = trap_S_RegisterSound(CG_AnnouncerSound("first_frag.ogg"), qfalse);
    cgs.media.perforatedSound = trap_S_RegisterSound(CG_AnnouncerSound("perforated.ogg"), qfalse);
    cgs.media.firstImpressiveSound = trap_S_RegisterSound(CG_AnnouncerSound("first_impressive.ogg"), qfalse);
    cgs.media.firstExcellentSound = trap_S_RegisterSound(CG_AnnouncerSound("first_excellent.ogg"), qfalse);
    cgs.media.firstHumiliationSound = trap_S_RegisterSound(CG_AnnouncerSound("first_gauntlet.ogg"), qfalse);
    cgs.media.headshotSound = trap_S_RegisterSound(CG_AnnouncerSound("headshot.ogg"), qfalse);
    cgs.media.accuracySound = trap_S_RegisterSound(CG_AnnouncerSound("accuracy.ogg"), qfalse);
    cgs.media.quadGodSound = trap_S_RegisterSound(CG_AnnouncerSound("quad_god.ogg"), qfalse);
    cgs.media.takenLeadSound = trap_S_RegisterSound(CG_AnnouncerSound("lead_taken.ogg"), qfalse);
    cgs.media.tiedLeadSound = trap_S_RegisterSound(CG_AnnouncerSound("lead_tied.ogg"), qfalse);
    cgs.media.lostLeadSound = trap_S_RegisterSound(CG_AnnouncerSound("lead_lost.ogg"), qfalse);
    cgs.media.voteNow = trap_S_RegisterSound(CG_AnnouncerSound("vote_now.ogg"), qfalse);
    cgs.media.votePassed = trap_S_RegisterSound(CG_AnnouncerSound("vote_passed.ogg"), qfalse);
    cgs.media.voteFailed = trap_S_RegisterSound(CG_AnnouncerSound("vote_failed.ogg"), qfalse);
    cgs.media.winnerSound = trap_S_RegisterSound(CG_AnnouncerSound("you_win.ogg"), qfalse);
    cgs.media.loserSound = trap_S_RegisterSound(CG_AnnouncerSound("you_lose.ogg"), qfalse);

    for (i = 0; i < 4; i++) {
        Com_sprintf(name, sizeof(name), "sound/player/footsteps/step%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_NORMAL][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/boot%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_BOOT][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/flesh%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_FLESH][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/mech%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_MECH][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/energy%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_ENERGY][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/splash%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_SPLASH][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/clank%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_METAL][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/snow%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_SNOW][i] = trap_S_RegisterSound(name, qfalse);

        Com_sprintf(name, sizeof(name), "sound/player/footsteps/wood%i.ogg", i + 1);
        cgs.media.footsteps[FOOTSTEP_WOOD][i] = trap_S_RegisterSound(name, qfalse);
    }

    for (i = 1; i < bg_numItems; i++) {
        if (bg_itemlist[i].pickup_sound) {
            trap_S_RegisterSound(bg_itemlist[i].pickup_sound, qfalse);
        }
    }

    for (i = 1; i < MAX_SOUNDS; i++) {
        soundName = CG_ConfigString(CS_SOUNDS + i);
        if (!soundName[0]) {
            break;
        }
        if (soundName[0] == '*') {
            continue;
        }
        cgs.gameSounds[i] = trap_S_RegisterSound(soundName, qfalse);
    }

    cgs.media.battleSuitVoSound = trap_S_RegisterSound(CG_AnnouncerSound("battlesuit.ogg"), qfalse);
    cgs.media.hasteVoSound = trap_S_RegisterSound(CG_AnnouncerSound("haste.ogg"), qfalse);
    cgs.media.invisibilityVoSound = trap_S_RegisterSound(CG_AnnouncerSound("invisibility.ogg"), qfalse);
    cgs.media.quadDamageVoSound = trap_S_RegisterSound(CG_AnnouncerSound("quad_damage.ogg"), qfalse);
    cgs.media.regenerationVoSound = trap_S_RegisterSound(CG_AnnouncerSound("regeneration.ogg"), qfalse);
    cgs.media.armorRegenVoSound = trap_S_RegisterSound(CG_AnnouncerSound("armor_regen.ogg"), qfalse);
    cgs.media.damageVoSound = trap_S_RegisterSound(CG_AnnouncerSound("damage.ogg"), qfalse);
    cgs.media.guardVoSound = trap_S_RegisterSound(CG_AnnouncerSound("guard.ogg"), qfalse);
    cgs.media.scoutVoSound = trap_S_RegisterSound(CG_AnnouncerSound("scout.ogg"), qfalse);
    cgs.media.flightSound = trap_S_RegisterSound("sound/items/flight.ogg", qfalse);
    cgs.media.medkitSound = trap_S_RegisterSound("sound/items/use_medkit.ogg", qfalse);
    cgs.media.quadSound = trap_S_RegisterSound("sound/items/damage3.ogg", qfalse);
    cgs.media.sfx_ric1 = trap_S_RegisterSound("sound/weapons/machinegun/ric1.ogg", qfalse);
    cgs.media.sfx_ric2 = trap_S_RegisterSound("sound/weapons/machinegun/ric2.ogg", qfalse);
    cgs.media.sfx_ric3 = trap_S_RegisterSound("sound/weapons/machinegun/ric3.ogg", qfalse);
    cgs.media.sfx_rockexp = trap_S_RegisterSound("sound/weapons/rocket/rocklx1a.ogg", qfalse);
    cgs.media.sfx_plasmaexp = trap_S_RegisterSound("sound/weapons/plasma/plasmx1a.ogg", qfalse);
    cgs.media.sfx_proxexp = trap_S_RegisterSound("sound/weapons/proxmine/wstbexpl.ogg", qfalse);
    cgs.media.sfx_nghit = trap_S_RegisterSound("sound/weapons/nailgun/wnalimpd.ogg", qfalse);
    cgs.media.sfx_nghitflesh = trap_S_RegisterSound("sound/weapons/nailgun/wnalimpl.ogg", qfalse);
    cgs.media.sfx_nghitmetal = trap_S_RegisterSound("sound/weapons/nailgun/wnalimpm.ogg", qfalse);
    cgs.media.sfx_chghit = trap_S_RegisterSound("sound/weapons/vulcan/wvulimpd.ogg", qfalse);
    cgs.media.sfx_chghitflesh = trap_S_RegisterSound("sound/weapons/vulcan/wvulimpl.ogg", qfalse);
    cgs.media.sfx_chghitmetal = trap_S_RegisterSound("sound/weapons/vulcan/wvulimpm.ogg", qfalse);
    cgs.media.chaingunWindSound = trap_S_RegisterSound("sound/weapons/vulcan/wvulwind.ogg", qfalse);
    cgs.media.weaponHoverSound = trap_S_RegisterSound("sound/weapons/weapon_hover.ogg", qfalse);
    cgs.media.grappleHitSound = trap_S_RegisterSound("sound/weapons/grapple/grhit.ogg", qfalse);
    cgs.media.kamikazeExplodeSound = trap_S_RegisterSound("sound/items/kam_explode.ogg", qfalse);
    cgs.media.kamikazeImplodeSound = trap_S_RegisterSound("sound/items/kam_implode.ogg", qfalse);
    cgs.media.kamikazeFarSound = trap_S_RegisterSound("sound/items/kam_explode_far.ogg", qfalse);
    cgs.media.youSuckSound = trap_S_RegisterSound("sound/misc/yousuck.ogg", qfalse);
    cgs.media.wstbimplSound = trap_S_RegisterSound("sound/weapons/proxmine/wstbimpl.ogg", qfalse);
    cgs.media.wstbimpmSound = trap_S_RegisterSound("sound/weapons/proxmine/wstbimpm.ogg", qfalse);
    cgs.media.wstbimpdSound = trap_S_RegisterSound("sound/weapons/proxmine/wstbimpd.ogg", qfalse);
    cgs.media.wstbactvSound = trap_S_RegisterSound("sound/weapons/proxmine/wstbactv.ogg", qfalse);
    cgs.media.regenSound = trap_S_RegisterSound("sound/items/regen.ogg", qfalse);
    cgs.media.armorPickupSound = trap_S_RegisterSound("sound/misc/ar1_pkup.ogg", qfalse);
    cgs.media.protectSound = trap_S_RegisterSound("sound/items/protect3.ogg", qfalse);
    cgs.media.n_healthSound = trap_S_RegisterSound("sound/items/n_health.ogg", qfalse);
    cgs.media.hgrenb1aSound = trap_S_RegisterSound("sound/weapons/grenade/hgrenb1a.ogg", qfalse);
    cgs.media.hgrenb2aSound = trap_S_RegisterSound("sound/weapons/grenade/hgrenb2a.ogg", qfalse);
    cgs.media.timPumpSound = trap_S_RegisterSound("sound/misc/tim_pump.ogg", qfalse);
}

static void CG_RegisterGraphics(void) {
    int i;
    char items[MAX_ITEMS + 1];
    int gorePack;
    char gorePackList[1024];
    static char* sb_nums[11] = {
        "gfx/2d/numbers/zero_32b",
        "gfx/2d/numbers/one_32b",
        "gfx/2d/numbers/two_32b",
        "gfx/2d/numbers/three_32b",
        "gfx/2d/numbers/four_32b",
        "gfx/2d/numbers/five_32b",
        "gfx/2d/numbers/six_32b",
        "gfx/2d/numbers/seven_32b",
        "gfx/2d/numbers/eight_32b",
        "gfx/2d/numbers/nine_32b",
        "gfx/2d/numbers/minus_32b",
    };
    cgs.media.domShadowShader = trap_R_RegisterShader("domShadow");

    gorePack = trap_FS_GetFileList("dlc_gibs", "", gorePackList, sizeof(gorePackList));

    memset(&cg.refdef, 0, sizeof(cg.refdef));
    trap_R_ClearScene();

    CG_LoadingString(cgs.mapname);

    trap_R_LoadWorldMap(cgs.mapname);

    CG_LoadingString("game media");

    for (i = 0; i < 11; i++) {
        cgs.media.numberShaders[i] = trap_R_RegisterShader(sb_nums[i]);
    }

    cgs.media.botSkillShaders[0] = trap_R_RegisterShader("menu/art/skill1.png");
    cgs.media.botSkillShaders[1] = trap_R_RegisterShader("menu/art/skill2.png");
    cgs.media.botSkillShaders[2] = trap_R_RegisterShader("menu/art/skill3.png");
    cgs.media.botSkillShaders[3] = trap_R_RegisterShader("menu/art/skill4.png");
    cgs.media.botSkillShaders[4] = trap_R_RegisterShader("menu/art/skill5.png");

    if (gorePack > 0) {
        cgs.media.viewBloodShader = trap_R_RegisterShader("viewBloodBlend");
    }
    cgs.media.viewDamageShader = trap_R_RegisterShader("viewDamageBlend");

    cgs.media.deferShader = trap_R_RegisterShaderNoMip("gfx/2d/defer.png");
    cgs.media.obituaryDirectHit = trap_R_RegisterShader("gfx/2d/qz_directHit");

    cgs.media.scoreboardName = trap_R_RegisterShaderNoMip("menu/tab/name.tga");
    cgs.media.scoreboardPing = trap_R_RegisterShaderNoMip("menu/tab/ping.tga");
    cgs.media.scoreboardScore = trap_R_RegisterShaderNoMip("menu/tab/score.tga");
    cgs.media.scoreboardTime = trap_R_RegisterShaderNoMip("menu/tab/time.tga");

    if (cgs.gametype == GT_DUEL) {
        cgs.media.duelPlateReady[0] = trap_R_RegisterShader("ui/assets/score/1st_plyr_ready.tga");
        cgs.media.duelPlateNotReady[0] = trap_R_RegisterShader("ui/assets/score/1st_plyr_notready.tga");
        cgs.media.duelPlateReady[1] = trap_R_RegisterShader("ui/assets/score/2nd_plyr_ready.tga");
        cgs.media.duelPlateNotReady[1] = trap_R_RegisterShader("ui/assets/score/2nd_plyr_notready.tga");
        cgs.media.duelPlateLeads[0] = trap_R_RegisterShader("ui/assets/score/1st_plyr_leads.tga");
        cgs.media.duelPlateTied[0] = trap_R_RegisterShader("ui/assets/score/1st_plyr_tied.tga");
        cgs.media.duelPlateTrails[0] = trap_R_RegisterShader("ui/assets/score/1st_plyr_trails.tga");
        cgs.media.duelPlateLeads[1] = trap_R_RegisterShader("ui/assets/score/2nd_plyr_leads.tga");
        cgs.media.duelPlateTied[1] = trap_R_RegisterShader("ui/assets/score/2nd_plyr_tied.tga");
        cgs.media.duelPlateTrails[1] = trap_R_RegisterShader("ui/assets/score/2nd_plyr_trails.tga");
    }
    if (cgs.gametype >= GT_FREEZE) {
        cgs.media.thawIconShader = trap_R_RegisterShader("icons/thaw");
        cgs.media.iceWhiteModel = trap_R_RegisterModel("models/gibs/brain.md3");
        cgs.media.iceBlueModel = trap_R_RegisterModel("models/gibs/abdomen.md3");
    }

    cgs.media.smokePuffShader = trap_R_RegisterShader("smokePuff");
    cgs.media.smokePuffRageProShader = trap_R_RegisterShader("smokePuffRagePro");
    cgs.media.shotgunSmokePuffShader = trap_R_RegisterShader("shotgunSmokePuff");

    cgs.media.nailPuffShader = trap_R_RegisterShader("nailtrail");
    cgs.media.blueProxMine = trap_R_RegisterModel("models/weaphits/proxmineb.md3");

    cgs.media.plasmaBallShader = trap_R_RegisterShader("sprites/plasma1");
    cgs.media.plasmaSquareShader = trap_R_RegisterShader("qz/plasmaSquare");
    if (gorePack > 0) {
        cgs.media.bloodSprayShaders[0] = trap_R_RegisterShader("bloodSpray1");
        cgs.media.bloodSprayShaders[1] = trap_R_RegisterShader("bloodSpray2");
        cgs.media.bloodSprayShaders[2] = trap_R_RegisterShader("bloodSpray3");
        cgs.media.bloodSprayShaders[3] = trap_R_RegisterShader("bloodSpray4");
    }
    cgs.media.bloodTrailShader = cgs.media.bloodSprayShaders[0];
    cgs.media.lagometerShader = trap_R_RegisterShader("lagometer");
    cgs.media.connectionShader = trap_R_RegisterShader("disconnected");
    cgs.media.netShader = trap_R_RegisterShaderNoMip("gfx/2d/net.jpg");

    cgs.media.waterBubbleShader = trap_R_RegisterShader("waterBubble");
    cgs.media.vignetteShader = trap_R_RegisterShader("gfx/misc/vignette");

    cgs.media.timerIcons[TIMER_ICON_ARMOR] = trap_R_RegisterShader("gfx/2d/timer/armor");
    cgs.media.timerIcons[TIMER_ICON_BS] = trap_R_RegisterShader("gfx/2d/timer/bs");
    cgs.media.timerIcons[TIMER_ICON_HASTE] = trap_R_RegisterShader("gfx/2d/timer/haste");
    cgs.media.timerIcons[TIMER_ICON_HEALTH] = trap_R_RegisterShader("gfx/2d/timer/health");
    cgs.media.timerIcons[TIMER_ICON_INVIS] = trap_R_RegisterShader("gfx/2d/timer/invis");
    cgs.media.timerIcons[TIMER_ICON_MEDKIT] = trap_R_RegisterShader("gfx/2d/timer/medkit");
    cgs.media.timerIcons[TIMER_ICON_QUAD] = trap_R_RegisterShader("gfx/2d/timer/quad");
    cgs.media.timerIcons[TIMER_ICON_REGEN] = trap_R_RegisterShader("gfx/2d/timer/regen");
    cgs.media.timerIcons[TIMER_ICON_UNKNOWN] = trap_R_RegisterShader("gfx/2d/timer/unknown");
    cgs.media.timerSlices[0][0] = trap_R_RegisterShader("gfx/2d/timer/slice5");
    cgs.media.timerSlices[0][1] = trap_R_RegisterShader("gfx/2d/timer/slice5_current");
    cgs.media.timerSlices[1][0] = trap_R_RegisterShader("gfx/2d/timer/slice7");
    cgs.media.timerSlices[1][1] = trap_R_RegisterShader("gfx/2d/timer/slice7_current");
    cgs.media.timerSlices[2][0] = trap_R_RegisterShader("gfx/2d/timer/slice12");
    cgs.media.timerSlices[2][1] = trap_R_RegisterShader("gfx/2d/timer/slice12_current");
    cgs.media.timerSlices[3][0] = trap_R_RegisterShader("gfx/2d/timer/slice24");
    cgs.media.timerSlices[3][1] = trap_R_RegisterShader("gfx/2d/timer/slice24_current");

    cgs.media.tracerShader = trap_R_RegisterShader("gfx/misc/tracer");
    cgs.media.sparkParticleShader = trap_R_RegisterShader("gfx/misc/tracer");
    cgs.media.selectShader = trap_R_RegisterShader("gfx/2d/select");
    cgs.media.weaponBarHighlightShader = trap_R_RegisterShader("ui/assets/hud/weaplit2.tga");
    cgs.media.weaponBarIdleShader[0] = trap_R_RegisterShader("ui/assets/hud/weapidle1.tga");
    cgs.media.weaponBarIdleShader[1] = trap_R_RegisterShader("ui/assets/hud/weapidle2.tga");
    cgs.media.infiniteAmmoShader = trap_R_RegisterShader("icons/infinite.tga");

    for (i = 1; i < NUM_CROSSHAIRS; i++) {
        cgs.media.crosshairShader[i] = trap_R_RegisterShader(va("gfx/2d/crosshair%i", i));
    }

    cgs.media.backTileShader = trap_R_RegisterShader("gfx/2d/backtile");
    cgs.media.noammoShader = trap_R_RegisterShader("icons/noammo");
    cgs.media.fragIconShader = trap_R_RegisterShader("icons/icon_frag");

    cgs.media.quadShader = trap_R_RegisterShader("powerups/quad");
    for (i = 0; i < ARRAY_LEN(cgs.media.enemyOutlineShader); i++) {
        cgs.media.enemyOutlineShader[i] = trap_R_RegisterShader(va("qzOutline%i", i));
    }
    cgs.media.enemyOutlineSmooth[0] = trap_R_RegisterShader("qzOutlineS0");
    for (i = 1; cgs.media.enemyOutlineSmooth[0] && i < ARRAY_LEN(cgs.media.enemyOutlineSmooth); i++) {
        cgs.media.enemyOutlineSmooth[i] = trap_R_RegisterShader(va("qzOutlineS%i", i));
        if (!cgs.media.enemyOutlineSmooth[i]) {
            cgs.media.enemyOutlineSmooth[0] = 0;
        }
    }
    cgs.media.quadWeaponShader = trap_R_RegisterShader("powerups/quadWeapon");
    CG_InitBrightItems();
    cgs.media.battleSuitShader = trap_R_RegisterShader("powerups/battleSuit");
    cgs.media.battleWeaponShader = trap_R_RegisterShader("powerups/battleWeapon");
    cgs.media.invisShader = trap_R_RegisterShader("powerups/invisibility");
    cgs.media.ghostWeaponShader = trap_R_RegisterShader("ghostWeaponShader");
    cgs.media.regenShader = trap_R_RegisterShader("powerups/regen");
    cgs.media.spawnArmorShader = trap_R_RegisterShader("powerups/spawnArmor");
    cgs.media.spawnArmor2Shader = trap_R_RegisterShader("powerups/spawnArmor2");
    cgs.media.noPlayerClipShader = trap_R_RegisterShader("noPlayerClipShader");
    cgs.media.gooShader = trap_R_RegisterShader("powerups/goo");
    switch (cgs.gametype) {
        case GT_FFA:
        case GT_RACE:
        case GT_HARVESTER:
        case GT_DOMINATION:
            break;
        default:
            cgs.media.powerupPoi[0] = trap_R_RegisterShaderNoMip("gfx/2d/powerup/quad");
            cgs.media.powerupPoi[1] = trap_R_RegisterShaderNoMip("gfx/2d/powerup/bs");
            cgs.media.powerupPoi[3] = trap_R_RegisterShaderNoMip("gfx/2d/powerup/invis");
            cgs.media.powerupPoi[2] = trap_R_RegisterShaderNoMip("gfx/2d/powerup/haste");
            cgs.media.powerupPoi[4] = trap_R_RegisterShaderNoMip("gfx/2d/powerup/regen");
            cgs.media.powerupIncomingShader = trap_R_RegisterShaderNoMip("gfx/2d/powerup/incoming");
            break;
    }
    if (cgs.gametype == GT_FFA) {
        cgs.media.quadHogPoiShader = trap_R_RegisterShaderNoMip("gfx/2d/quad_hog/quadhog");
    }
    cgs.media.hastePuffShader = trap_R_RegisterShader("hasteSmokePuff");

    cgs.media.gametypeIcon[GT_FFA]        = trap_R_RegisterShaderNoMip("ui/assets/hud/ffa");
    cgs.media.gametypeIcon[GT_DUEL]       = trap_R_RegisterShaderNoMip("ui/assets/hud/duel");
    cgs.media.gametypeIcon[GT_RACE]       = trap_R_RegisterShaderNoMip("ui/assets/hud/race");
    cgs.media.gametypeIcon[GT_TEAM]       = trap_R_RegisterShaderNoMip("ui/assets/hud/tdm");
    cgs.media.gametypeIcon[GT_CA]         = trap_R_RegisterShaderNoMip("ui/assets/hud/ca");
    cgs.media.gametypeIcon[GT_CTF]        = trap_R_RegisterShaderNoMip("ui/assets/hud/ctf");
    cgs.media.gametypeIcon[GT_1FCTF]      = trap_R_RegisterShaderNoMip("ui/assets/hud/1f");
    cgs.media.gametypeIcon[GT_OBELISK]    = trap_R_RegisterShaderNoMip("ui/assets/hud/ob");
    cgs.media.gametypeIcon[GT_HARVESTER]  = trap_R_RegisterShaderNoMip("ui/assets/hud/har");
    cgs.media.gametypeIcon[GT_FREEZE]     = trap_R_RegisterShaderNoMip("ui/assets/hud/ft");
    cgs.media.gametypeIcon[GT_DOMINATION] = trap_R_RegisterShaderNoMip("ui/assets/hud/dom");
    cgs.media.gametypeIcon[GT_AD]         = trap_R_RegisterShaderNoMip("ui/assets/hud/ad");
    cgs.media.gametypeIcon[GT_RR]         = trap_R_RegisterShaderNoMip("ui/assets/hud/rr");
    cgs.media.raceNavShader = trap_R_RegisterShader("gfx/misc/racenav.jpg");

    cgs.media.keyGoldModel = trap_R_RegisterModel("models/powerups/keys/key_gold.md3");

    switch (cgs.gametype) {
        case GT_RACE:
        case GT_CTF:
        case GT_1FCTF:
        case GT_OBELISK:
        case GT_DOMINATION:
        case GT_AD: {
            static const char* flagStatusShaders[12] = {
                "gfx/2d/flag_status/flag_at_base.tga",
                "gfx/2d/flag_status/flag_taken.tga",
                "gfx/2d/flag_status/flag_dropped.tga",
                "gfx/2d/flag_status/flag_stolen.tga",
                "gfx/2d/flag_status/red_flag_at_base.tga",
                "gfx/2d/flag_status/red_flag_taken.tga",
                "gfx/2d/flag_status/red_flag_dropped.tga",
                "gfx/2d/flag_status/red_flag_stolen.tga",
                "gfx/2d/flag_status/blue_flag_at_base.tga",
                "gfx/2d/flag_status/blue_flag_taken.tga",
                "gfx/2d/flag_status/blue_flag_dropped.tga",
                "gfx/2d/flag_status/blue_flag_stolen.tga",
            };

            cgs.media.redFlagModel = trap_R_RegisterModel("models/flags/r_flag.md3");
            cgs.media.blueFlagModel = trap_R_RegisterModel("models/flags/b_flag.md3");
            cgs.media.raceFlagR = trap_R_RegisterModel("models/flag3/r_flag3.md3");
            cgs.media.raceFlagB = trap_R_RegisterModel("models/flag3/b_flag3.md3");
            cgs.media.raceFlagF = trap_R_RegisterModel("models/flag3/f_flag3.md3");
            cgs.media.raceFlagG = trap_R_RegisterModel("models/flag3/g_flag3.md3");
            for (i = 0; i < 12; i++) {
                cgs.media.flagStatusHandles[i] = trap_R_RegisterShaderNoMip(flagStatusShaders[i]);
            }
            cgs.media.flagTrackPointerShader = trap_R_RegisterShaderNoMip("gfx/2d/flag_status/track_pointer.tga");
            cgs.media.flagPoleModel = trap_R_RegisterModel("models/flag2/flagpole.md3");
            cgs.media.flagFlapModel = trap_R_RegisterModel("models/flag2/flagflap3.md3");
            cgs.media.redFlagFlapSkin = trap_R_RegisterSkin("models/flag2/red.skin");
            cgs.media.blueFlagFlapSkin = trap_R_RegisterSkin("models/flag2/blue.skin");
            cgs.media.neutralFlagFlapSkin = trap_R_RegisterSkin("models/flag2/white.skin");
            cgs.media.redFlagBaseModel = trap_R_RegisterModel("models/mapobjects/flagbase/red_base.md3");
            cgs.media.blueFlagBaseModel = trap_R_RegisterModel("models/mapobjects/flagbase/blue_base.md3");
            cgs.media.neutralFlagBaseModel = trap_R_RegisterModel("models/mapobjects/flagbase/ntrl_base.md3");
            break;
        }
        default:
            break;
    }
    if (cgs.gametype == GT_1FCTF || cgs.gametype == GT_DOMINATION || cgs.gametype == GT_AD ||
        cgs.gametype == GT_RACE) {
        cgs.media.neutralFlagModel = trap_R_RegisterModel("models/flags/n_flag.md3");
        cgs.media.droppedFlagModel = trap_R_RegisterModel("models/flags/d_flag.md3");
        cgs.media.raceFlagN = trap_R_RegisterModel("models/flag3/n_flag3.md3");
        cgs.media.raceFlagD = trap_R_RegisterModel("models/flag3/d_flag3.md3");
    }
    if (cgs.gametype == GT_1FCTF || cgs.gametype == GT_HARVESTER) {
        cgs.media.harvesterModel = trap_R_RegisterModel("models/powerups/harvester/harvester.md3");
        cgs.media.harvesterRedSkin = trap_R_RegisterSkin("models/powerups/harvester/red.skin");
        cgs.media.harvesterBlueSkin = trap_R_RegisterSkin("models/powerups/harvester/blue.skin");
        cgs.media.harvesterNeutralModel = trap_R_RegisterModel("models/powerups/obelisk/obelisk.md3");
    }
    if (cgs.gametype == GT_HARVESTER) {
        cgs.media.redCubeModel = trap_R_RegisterModel("models/powerups/orb/r_orb.md3");
        cgs.media.blueCubeModel = trap_R_RegisterModel("models/powerups/orb/b_orb.md3");
        cgs.media.redCubeIcon = trap_R_RegisterShader("icons/skull_red");
        cgs.media.blueCubeIcon = trap_R_RegisterShader("icons/skull_blue");
        cgs.media.harvesterCaptureShader = trap_R_RegisterShaderNoMip("gfx/2d/har/poi_capture");
    }
    if (cgs.gametype == GT_OBELISK) {
        cgs.media.overloadBaseModel = trap_R_RegisterModel("models/powerups/overload_base.md3");
        cgs.media.overloadTargetModel = trap_R_RegisterModel("models/powerups/overload_target.md3");
        cgs.media.overloadLightsModel = trap_R_RegisterModel("models/powerups/overload_lights.md3");
        cgs.media.overloadEnergyModel = trap_R_RegisterModel("models/powerups/overload_energy.md3");
    }
    if (cgs.gametype == GT_DOMINATION || cgs.gametype == GT_RACE) {
        cgs.media.domPointModel = trap_R_RegisterModel("models/powerups/domination/dompoint.md3");
        cgs.media.domSkinRed = trap_R_RegisterSkin("models/powerups/domination/domred.skin");
        cgs.media.domSkinBlue = trap_R_RegisterSkin("models/powerups/domination/domblue.skin");
        cgs.media.domSkinNeutral = trap_R_RegisterSkin("models/powerups/domination/domntrl.skin");
    }
    if (cgs.gametype == GT_DOMINATION) {
        for (i = 0; i < 5; i++) {
            cgs.media.domCaptureShader[i] = trap_R_RegisterShaderNoMip(va("gfx/2d/dom_point/dom_cap_%c", 'a' + i));
        }
        for (i = 0; i < 5; i++) {
            cgs.media.domDefendShader[i] = trap_R_RegisterShaderNoMip(va("gfx/2d/dom_point/dom_def_%c", 'a' + i));
        }
        for (i = 0; i < 5; i++) {
            cgs.media.domCaptureDistShader[i] =
                trap_R_RegisterShaderNoMip(va("gfx/2d/dom_point/dom_cap_%c_dist", 'a' + i));
        }
        for (i = 0; i < 5; i++) {
            cgs.media.domDefendDistShader[i] =
                trap_R_RegisterShaderNoMip(va("gfx/2d/dom_point/dom_def_%c_dist", 'a' + i));
        }
    }
    switch (cgs.gametype) {
        case GT_RACE:
        case GT_CTF:
        case GT_1FCTF:
        case GT_OBELISK:
        case GT_HARVESTER:
        case GT_DOMINATION:
        case GT_AD:
            cgs.media.raceMarkerStart = trap_R_RegisterShaderNoMip("gfx/2d/race/start");
            cgs.media.raceMarkerCheckpoint = trap_R_RegisterShaderNoMip("gfx/2d/race/checkpoint");
            cgs.media.raceMarkerFinish = trap_R_RegisterShaderNoMip("gfx/2d/race/finish");
            break;
        default:
            break;
    }

    cgs.media.healthSegmentShader = trap_R_RegisterShader("gfx/2d/health_segment.tga");
    cgs.media.cmdUpShader = trap_R_RegisterShaderNoMip("gfx/2d/race/cmd_up");
    cgs.media.cmdDownShader = trap_R_RegisterShaderNoMip("gfx/2d/race/cmd_down");
    cgs.media.cmdRightShader = trap_R_RegisterShaderNoMip("gfx/2d/race/cmd_right");
    cgs.media.cmdLeftShader = trap_R_RegisterShaderNoMip("gfx/2d/race/cmd_left");

    if (cgs.gametype == GT_RR) {
        cgs.media.infectedShader = trap_R_RegisterShaderNoMip("gfx/2d/infected/bite");
    }

    cgs.media.redKamikazeShader = trap_R_RegisterShader("models/weaphits/kamikred");
    cgs.media.dustPuffShader = trap_R_RegisterShader("hasteSmokePuff");
    cgs.media.debrisPuffShader = trap_R_RegisterShader("surfacePuff");

    if (cgs.gametype >= GT_TEAM) {
        cgs.media.friendShader = trap_R_RegisterShader("sprites/friend");
        cgs.media.friendHitShader = trap_R_RegisterShader("sprites/friend_hit");
        cgs.media.friendDeadShader = trap_R_RegisterShader("sprites/friend_dead");
        cgs.media.teamStatusBar = trap_R_RegisterShader("gfx/2d/colorbar");
        cgs.media.blueKamikazeShader = trap_R_RegisterShader("models/weaphits/kamikblu");
        cgs.media.frozenShader = trap_R_RegisterShader("sprites/frozen");
    }
    if (cgs.gametype == GT_CTF || cgs.gametype == GT_1FCTF || cgs.gametype == GT_AD) {
        cgs.media.flagCarrierShader = trap_R_RegisterShader("sprites/flagcarrier");
        cgs.media.flagCarrierHitShader = trap_R_RegisterShader("sprites/flagcarrier_hit");
        cgs.media.poiShader = trap_R_RegisterShader("sprites/neutralflagcarrier");
    }

    cgs.media.armorModel = trap_R_RegisterModel("models/powerups/armor/armor_yel.md3");
    cgs.media.armorIcon = trap_R_RegisterShaderNoMip("icons/iconr_yellow");

    cgs.media.machinegunBrassModel = trap_R_RegisterModel("models/weapons2/shells/m_shell.md3");
    cgs.media.shotgunBrassModel = trap_R_RegisterModel("models/weapons2/shells/s_shell.md3");

    cgs.media.smoke2 = trap_R_RegisterModel("models/weapons2/shells/s_shell.md3");

    cgs.media.balloonShader = trap_R_RegisterShader("sprites/balloon3");
    cgs.media.voiceWindowShader = trap_R_RegisterShader("ui/assets/voiceWindow");
    cgs.media.scoreMutedShader = trap_R_RegisterShader("ui/assets/score/muted");
    cgs.media.qzBadgeShader = trap_R_RegisterShaderNoMip("gfx/2d/qz_verified");
    cgs.media.qzBadgePreviewShader = trap_R_RegisterShaderNoMip("gfx/2d/qz_verified_preview");
    cgs.media.qzBadgeBetaShader = trap_R_RegisterShaderNoMip("gfx/2d/qz_verified_beta");
    cgs.media.scoreSpeakingShader = trap_R_RegisterShader("ui/assets/score/speaking");

    cgs.media.bloodExplosionShader = cgs.media.bloodSprayShaders[0];

    cgs.media.bulletFlashModel = trap_R_RegisterModel("models/weaphits/bullet.md3");
    cgs.media.ringFlashModel = trap_R_RegisterModel("models/weaphits/ring02.md3");
    cgs.media.dishFlashModel = trap_R_RegisterModel("models/weaphits/boom01.md3");
    cgs.media.teleportEffectModel = trap_R_RegisterModel("models/powerups/pop.md3");
    {
        qtime_t now;

        trap_RealTime(&now);
        cgs.media.santaHatModel = 0;
        if (now.tm_mon == 11 && now.tm_mday >= 20 && now.tm_mday <= 25) {
            cgs.media.santaHatModel = trap_R_RegisterModel("models/qz/gorro/gorro.md3");
        }
    }

    cgs.media.kamikazeEffectModel = trap_R_RegisterModel("models/weaphits/kamboom2.md3");
    cgs.media.kamikazeShockWave = trap_R_RegisterModel("models/weaphits/kamwave.md3");
    cgs.media.kamikazeHeadModel = trap_R_RegisterModel("models/powerups/kamikazi.md3");
    cgs.media.kamikazeHeadTrail = trap_R_RegisterModel("models/powerups/trailtest.md3");
    cgs.media.guardPowerupModel = trap_R_RegisterModel("models/powerups/guard_player.md3");
    cgs.media.scoutPowerupModel = trap_R_RegisterModel("models/powerups/scout_player.md3");
    cgs.media.doublerPowerupModel = trap_R_RegisterModel("models/powerups/doubler_player.md3");
    cgs.media.ammoRegenPowerupModel = trap_R_RegisterModel("models/powerups/ammo_player.md3");
    cgs.media.invulnerabilityImpactModel = trap_R_RegisterModel("models/powerups/shield/impact.md3");
    if (gorePack > 0) {
        cgs.media.invulnerabilityJuicedModel = trap_R_RegisterModel("dlc_gibs/juicer.md3");
    }
    cgs.media.medkitUsageModel = trap_R_RegisterModel("models/powerups/regen.md3");
    cgs.media.heartShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/selectedhealth.tga");
    cgs.media.invulnerabilityPowerupModel = trap_R_RegisterModel("models/powerups/shield/shield.md3");

    cgs.media.medalAccuracy = trap_R_RegisterShaderNoMip("medal_accuracy");
    cgs.media.medalAssist = trap_R_RegisterShaderNoMip("medal_assist");
    cgs.media.medalCapture = trap_R_RegisterShaderNoMip("medal_capture");
    cgs.media.medalComboKill = trap_R_RegisterShaderNoMip("medal_combokill");
    cgs.media.medalDefend = trap_R_RegisterShaderNoMip("medal_defense");
    cgs.media.medalExcellent = trap_R_RegisterShaderNoMip("medal_excellent");
    cgs.media.medalFirstFrag = trap_R_RegisterShaderNoMip("medal_firstfrag");
    cgs.media.medalGauntlet = trap_R_RegisterShaderNoMip("medal_gauntlet");
    cgs.media.medalHeadshot = trap_R_RegisterShaderNoMip("medal_headshot");
    cgs.media.medalImpressive = trap_R_RegisterShaderNoMip("medal_impressive");

    {
        fileHandle_t f;
        int n;

        if (trap_FS_FOpenFile("sprites/chat01.tga", &f, FS_READ) > 0) {
            trap_FS_FCloseFile(f);
            for (n = 0; n < 16; n++) {
                cgs.media.chatBalloonFrames[n] = trap_R_RegisterShader(va("sprites/qz_chat%02d", n + 1));
            }
        }
        if (trap_FS_FOpenFile("gfx/2d/key_up.tga", &f, FS_READ) > 0) {
            static const char* const keyNames[6] = {"up", "down", "left", "right", "jump", "crouch"};

            trap_FS_FCloseFile(f);
            for (n = 0; n < 6; n++) {
                cgs.media.keyShaders[n] = trap_R_RegisterShaderNoMip(va("gfx/2d/key_%s", keyNames[n]));
            }
        }

    }
    cgs.media.medalMidair = trap_R_RegisterShaderNoMip("medal_midair");
    cgs.media.medalPerfect = trap_R_RegisterShaderNoMip("medal_perfect");
    cgs.media.medalPerforated = trap_R_RegisterShaderNoMip("medal_perforated");
    cgs.media.medalQuadGod = trap_R_RegisterShaderNoMip("medal_quadgod");
    cgs.media.medalRampage = trap_R_RegisterShaderNoMip("medal_rampage");
    cgs.media.medalRevenge = trap_R_RegisterShaderNoMip("medal_revenge");

    {
        static const char* const medalNames[16] = {
            "accuracy", "assist", "capture", "combokill", "defend", "excellent", "firstfrag", "gauntlet",
            "headshot", "impressive", "midair", "perfect", "perforated", "quadgod", "rampage", "revenge"};
        const qhandle_t medalIcons[16] = {
            cgs.media.medalAccuracy, cgs.media.medalAssist, cgs.media.medalCapture, cgs.media.medalComboKill,
            cgs.media.medalDefend, cgs.media.medalExcellent, cgs.media.medalFirstFrag, cgs.media.medalGauntlet,
            cgs.media.medalHeadshot, cgs.media.medalImpressive, cgs.media.medalMidair, cgs.media.medalPerfect,
            cgs.media.medalPerforated, cgs.media.medalQuadGod, cgs.media.medalRampage, cgs.media.medalRevenge};
        fileHandle_t f;
        int m, n;

        for (m = 0; m < 16; m++) {
            cgs.media.medalFrameIcons[m] = medalIcons[m];
            if (trap_FS_FOpenFile(va("menu/medals/%s/1.tga", medalNames[m]), &f, FS_READ) <= 0) {
                continue;
            }
            trap_FS_FCloseFile(f);
            for (n = 0; n < 24; n++) {
                cgs.media.medalFrames[m][n] = trap_R_RegisterShaderNoMip(va("menu/medals/%s/%d", medalNames[m], n + 1));
            }
        }
    }

    cgs.media.pickupRA = trap_R_RegisterShaderNoMip("pickup_RA");
    cgs.media.pickupYA = trap_R_RegisterShaderNoMip("pickup_YA");
    cgs.media.pickupGA = trap_R_RegisterShaderNoMip("pickup_GA");
    cgs.media.pickupMH = trap_R_RegisterShaderNoMip("pickup_MH");
    cgs.media.pickupMK = trap_R_RegisterShaderNoMip("pickup_MK");
    cgs.media.pickupBlueFlag = trap_R_RegisterShaderNoMip("pickup_BLUEFLAG");
    cgs.media.pickupNeutralFlag = trap_R_RegisterShaderNoMip("pickup_NTRLFLAG");
    cgs.media.pickupRedFlag = trap_R_RegisterShaderNoMip("pickup_REDFLAG");
    cgs.media.pickupQuad = trap_R_RegisterShaderNoMip("pickup_QUAD");
    cgs.media.pickupBS = trap_R_RegisterShaderNoMip("pickup_BS");
    cgs.media.pickupRegen = trap_R_RegisterShaderNoMip("pickup_REGEN");
    cgs.media.pickupHaste = trap_R_RegisterShaderNoMip("pickup_HASTE");
    cgs.media.pickupInvis = trap_R_RegisterShaderNoMip("pickup_INVIS");

    if (gorePack > 0) {
        cgs.media.gibSkull = trap_R_RegisterModel("dlc_gibs/skull.md3");
        cgs.media.gibBrain = trap_R_RegisterModel("dlc_gibs/brain.md3");
        cgs.media.gibChest = trap_R_RegisterModel("dlc_gibs/chest.md3");
        cgs.media.gibAbdomen = trap_R_RegisterModel("dlc_gibs/abdomen.md3");
        cgs.media.gibIntestine = trap_R_RegisterModel("dlc_gibs/intestine.md3");
        cgs.media.gibArm = trap_R_RegisterModel("dlc_gibs/arm.md3");
        cgs.media.gibForearm = trap_R_RegisterModel("dlc_gibs/forearm.md3");
        cgs.media.gibFist = trap_R_RegisterModel("dlc_gibs/fist.md3");
        cgs.media.gibLeg = trap_R_RegisterModel("dlc_gibs/leg.md3");
        cgs.media.gibFoot = trap_R_RegisterModel("dlc_gibs/foot.md3");
        cgs.media.gibBrightShader = trap_R_RegisterShader("qzGibBright");
        cgs.media.gibDimShader = trap_R_RegisterShader("qzGibDim");
        cgs.media.gibColorShader = trap_R_RegisterShader("qzGibColor");
    }

    cgs.media.iceShardModel = trap_R_RegisterModel("models/gibs/sphere.md3");
    cgs.media.gibSphere = cgs.media.iceShardModel;
    cgs.media.deathEffectShader = trap_R_RegisterShader("deathEffect");
    cgs.media.gibSparkShader = trap_R_RegisterShader("gfx/misc/tracer");
    cgs.media.iceTrailShader = trap_R_RegisterShader("iceTrail");
    cgs.media.iceShardShader1 = trap_R_RegisterShader("powerups/ice1");
    cgs.media.iceShardShader2 = trap_R_RegisterShader("powerups/ice2");
    cgs.media.iceShardShader3 = trap_R_RegisterShader("powerups/ice3");
    cgs.media.tintedIceShardShader1 = trap_R_RegisterShader("qz/frozenIce1");
    cgs.media.tintedIceShardShader2 = trap_R_RegisterShader("qz/frozenIce2");
    cgs.media.tintedIceShardShader3 = trap_R_RegisterShader("qz/frozenIce3");
    cgs.media.iceMarkShader = trap_R_RegisterShader("iceMark");

    memset(cg_items, 0, sizeof(cg_items));
    memset(cg_weapons, 0, sizeof(cg_weapons));

    Q_strncpyz(items, CG_ConfigString(CS_ITEMS), sizeof(items));

    cg.weaponAvailability = 0;
    for (i = 1; i < bg_numItems; i++) {
        if (items[i] == '1') {
            if (bg_itemlist[i].giType == IT_WEAPON) {
                cg.weaponAvailability |= 1 << bg_itemlist[i].giTag;
            }
            CG_LoadingItem(i);
            CG_RegisterItemVisuals(i);
        }
    }

    cgs.media.bulletMarkShader = trap_R_RegisterShader("gfx/damage/bullet_mrk");
    cgs.media.crackedMarkShader = trap_R_RegisterShader("gfx/damage/cracked_mrk");
    cgs.media.burnMarkShader = trap_R_RegisterShader("gfx/damage/burn_med_mrk");
    cgs.media.holeMarkShader = trap_R_RegisterShader("gfx/damage/hole_lg_mrk");
    cgs.media.energyMarkShader = trap_R_RegisterShader("gfx/damage/plasma_mrk");
    cgs.media.shadowMarkShader = trap_R_RegisterShader("markShadow");
    cgs.media.wakeMarkShader = trap_R_RegisterShader("wake");
    cgs.media.bloodMarkShader = cgs.media.bloodSprayShaders[0];

    cgs.numInlineModels = trap_CM_NumInlineModels();
    for (i = 1; i < cgs.numInlineModels; i++) {
        char name[10];
        vec3_t mins, maxs;
        int j;

        Com_sprintf(name, sizeof(name), "*%i", i);
        cgs.inlineDrawModel[i] = trap_R_RegisterModel(name);
        trap_R_ModelBounds(cgs.inlineDrawModel[i], mins, maxs);
        for (j = 0; j < 3; j++) {
            cgs.inlineModelMidpoints[i][j] = mins[j] + 0.5 * (maxs[j] - mins[j]);
        }
        trap_CM_ModelReach(trap_CM_InlineModel(i), cgs.inlineModelReach[i][0], cgs.inlineModelReach[i][1]);
        cgs.inlineModelRadius[i] = RadiusFromBounds(cgs.inlineModelReach[i][0], cgs.inlineModelReach[i][1]);
    }

    for (i = 1; i < MAX_MODELS; i++) {
        const char* modelName;

        modelName = CG_ConfigString(CS_MODELS + i);
        if (!modelName[0]) {
            break;
        }
        cgs.gameModels[i] = trap_R_RegisterModel(modelName);
    }

    cgs.media.patrolShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/patrol.png");
    cgs.media.assaultShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/assault.png");
    cgs.media.campShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/camp.png");
    cgs.media.followShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/follow.png");
    cgs.media.defendShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/defend.png");
    cgs.media.teamLeaderShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/team_leader.png");
    cgs.media.retrieveShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/retrieve.png");
    cgs.media.escortShader = trap_R_RegisterShaderNoMip("ui/assets/statusbar/escort.png");
    cgs.media.cursor = trap_R_RegisterShaderNoMip("menu/art/3_cursor2");
    cgs.media.sizeCursor = trap_R_RegisterShaderNoMip("ui/assets/sizecursor.png");
    cgs.media.selectCursor = trap_R_RegisterShaderNoMip("ui/assets/3_cursor3");

    cgs.media.adAttackShader = trap_R_RegisterShaderNoMip("gfx/2d/ad/poi_attack");
    cgs.media.adCaptureShader = trap_R_RegisterShaderNoMip("gfx/2d/ad/poi_capture");
    cgs.media.adDefendShader = trap_R_RegisterShaderNoMip("gfx/2d/ad/poi_defend");

    trap_R_RegisterModel("models/players/james/lower.md3");
    trap_R_RegisterModel("models/players/james/upper.md3");
    trap_R_RegisterModel("models/players/james/head.md3");

    trap_R_RegisterModel("models/players/janet/lower.md3");
    trap_R_RegisterModel("models/players/janet/upper.md3");
    trap_R_RegisterModel("models/players/janet/head.md3");

    CG_ClearParticles();
}

static int QDECL CG_CompareSpectators(const void* a, const void* b) {
    const clientInfo_t* ca = &cgs.clientinfo[*(const int*)a];
    const clientInfo_t* cb = &cgs.clientinfo[*(const int*)b];

    if (ca->specOnly != cb->specOnly) {
        return (ca->specOnly > cb->specOnly) ? 1 : -1;
    }
    if (ca->playQueue > cb->playQueue) {
        return 1;
    }
    return (ca->playQueue == cb->playQueue) ? 0 : -1;
}

void CG_BuildSpectatorString(void) {
    int list[MAX_CLIENTS];
    int count = 0;
    int queued = 0;
    int i, place;
    clientInfo_t* ci;
    const char* prefix;
    char* in;
    char* out;

    for (i = 0; i < MAX_CLIENTS; i++) {
        if (cgs.clientinfo[i].infoValid && cgs.clientinfo[i].team == TEAM_SPECTATOR) {
            list[count++] = i;
        }
    }
    qsort(list, count, sizeof(list[0]), CG_CompareSpectators);

    memset(cg.notifyMessages, 0, sizeof(cg.notifyMessages));
    for (i = 0; i < count; i++) {
        ci = &cgs.clientinfo[list[i]];

        prefix = "";
        if (cgs.gametype == GT_DUEL) {
            if (ci->specOnly) {
                prefix = "^7(^5s^7)";
            } else if (ci->playQueue) {
                place = ci->playQueue;
                if (queued != place - 1) {
                    place = queued + 1;
                }
                prefix = va("(%d)", place);
                queued++;
            }
        }

        out = ci->name;
        for (in = ci->name; *in; in++) {
            if (*in == Q_COLOR_ESCAPE && in[1] && in[1] >= '0' && in[1] <= '7') {
                in++;
            } else if ((unsigned char)*in >= ' ') {
                *out++ = *in;
            }
        }
        *out = '\0';

        Q_strncpyz(cg.notifyMessages[i], va("%s%s", prefix, ci->name), sizeof(cg.notifyMessages[i]));
    }

    if (count != cg.notifyCount) {
        cg.notifyCount = count;
        if (count < cg.notifyScrollStart) {
            cg.notifyScrollStart = 0;
        }
    }
}

static void CG_RegisterClients(void) {
    int i;

    CG_LoadingClient(cg.clientNum);
    CG_NewClientInfo(cg.clientNum);

    for (i = 0; i < MAX_CLIENTS; i++) {
        const char* clientInfo;

        if (cg.clientNum == i) {
            continue;
        }

        clientInfo = CG_ConfigString(CS_PLAYERS + i);
        if (!clientInfo[0]) {
            continue;
        }
        CG_LoadingClient(i);
        CG_NewClientInfo(i);
    }
    CG_BuildSpectatorString();
}

const char* CG_ConfigString(int index) {
    if (index < 0 || index >= MAX_CONFIGSTRINGS) {
        CG_Error("CG_ConfigString: bad index: %i", index);
    }
    return cgs.gameState.stringData + cgs.gameState.stringOffsets[index];
}

void CG_StartMusic(void) {
    char* s;
    char parm1[MAX_QPATH], parm2[MAX_QPATH];

    s = (char*)CG_ConfigString(CS_MUSIC);
    Q_strncpyz(parm1, COM_Parse(&s), sizeof(parm1));
    Q_strncpyz(parm2, COM_Parse(&s), sizeof(parm2));

    trap_S_StartBackgroundTrack(parm1, parm2);
}

char* CG_GetMenuBuffer(const char* filename) {
    int len;
    fileHandle_t f;
    static char buf[MAX_MENUFILE];

    len = trap_FS_FOpenFile(filename, &f, FS_READ);
    if (!f) {
        trap_Print(va(S_COLOR_RED "menu file not found: %s, using default\n", filename));
        return NULL;
    }
    if (len >= MAX_MENUFILE) {
        trap_Print(va(S_COLOR_RED "menu file too large: %s is %i, max allowed is %i\n", filename, len, MAX_MENUFILE));
        trap_FS_FCloseFile(f);
        return NULL;
    }

    trap_FS_Read(buf, len, f);
    buf[len] = 0;
    trap_FS_FCloseFile(f);

    return buf;
}

qboolean CG_Asset_Parse(int handle) {
    pc_token_t token;
    const char* tempStr;

    if (!trap_PC_ReadToken(handle, &token))
        return qfalse;
    if (Q_stricmp(token.string, "{") != 0) {
        return qfalse;
    }

    while (1) {
        if (!trap_PC_ReadToken(handle, &token))
            return qfalse;

        if (Q_stricmp(token.string, "}") == 0) {
            return qtrue;
        }

        if (Q_stricmp(token.string, "font") == 0) {
            int pointSize;
            if (!PC_String_Parse(handle, &tempStr) || !PC_Int_Parse(handle, &pointSize)) {
                return qfalse;
            }
            if (!cgDC.Assets.fontRegistered) {
                cgDC.registerFont(tempStr, pointSize, &cgDC.Assets.textFont);
            }
            continue;
        }

        if (Q_stricmp(token.string, "smallFont") == 0) {
            int pointSize;
            if (!PC_String_Parse(handle, &tempStr) || !PC_Int_Parse(handle, &pointSize)) {
                return qfalse;
            }
            if (!cgDC.Assets.fontRegistered) {
                cgDC.registerFont(tempStr, pointSize, &cgDC.Assets.smallFont);
            }
            continue;
        }

        if (Q_stricmp(token.string, "bigfont") == 0) {
            int pointSize;
            if (!PC_String_Parse(handle, &tempStr) || !PC_Int_Parse(handle, &pointSize)) {
                return qfalse;
            }
            if (!cgDC.Assets.fontRegistered) {
                cgDC.registerFont(tempStr, pointSize, &cgDC.Assets.bigFont);
            }
            continue;
        }

        if (Q_stricmp(token.string, "gradientbar") == 0) {
            if (!PC_String_Parse(handle, &tempStr)) {
                return qfalse;
            }
            cgDC.Assets.gradientBar = trap_R_RegisterShaderNoMip(tempStr);
            continue;
        }

        if (Q_stricmp(token.string, "menuEnterSound") == 0) {
            if (!PC_String_Parse(handle, &tempStr)) {
                return qfalse;
            }
            cgDC.Assets.menuEnterSound = trap_S_RegisterSound(tempStr, qfalse);
            continue;
        }

        if (Q_stricmp(token.string, "menuExitSound") == 0) {
            if (!PC_String_Parse(handle, &tempStr)) {
                return qfalse;
            }
            cgDC.Assets.menuExitSound = trap_S_RegisterSound(tempStr, qfalse);
            continue;
        }

        if (Q_stricmp(token.string, "itemFocusSound") == 0) {
            if (!PC_String_Parse(handle, &tempStr)) {
                return qfalse;
            }
            cgDC.Assets.itemFocusSound = trap_S_RegisterSound(tempStr, qfalse);
            continue;
        }

        if (Q_stricmp(token.string, "menuBuzzSound") == 0) {
            if (!PC_String_Parse(handle, &tempStr)) {
                return qfalse;
            }
            cgDC.Assets.menuBuzzSound = trap_S_RegisterSound(tempStr, qfalse);
            continue;
        }

        if (Q_stricmp(token.string, "cursor") == 0) {
            if (!PC_String_Parse(handle, &cgDC.Assets.cursorStr)) {
                return qfalse;
            }
            cgDC.Assets.cursor = trap_R_RegisterShaderNoMip(cgDC.Assets.cursorStr);
            continue;
        }

        if (Q_stricmp(token.string, "fadeClamp") == 0) {
            if (!PC_Float_Parse(handle, &cgDC.Assets.fadeClamp)) {
                return qfalse;
            }
            continue;
        }

        if (Q_stricmp(token.string, "fadeCycle") == 0) {
            if (!PC_Int_Parse(handle, &cgDC.Assets.fadeCycle)) {
                return qfalse;
            }
            continue;
        }

        if (Q_stricmp(token.string, "fadeAmount") == 0) {
            if (!PC_Float_Parse(handle, &cgDC.Assets.fadeAmount)) {
                return qfalse;
            }
            continue;
        }

        if (Q_stricmp(token.string, "shadowX") == 0) {
            if (!PC_Float_Parse(handle, &cgDC.Assets.shadowX)) {
                return qfalse;
            }
            continue;
        }

        if (Q_stricmp(token.string, "shadowY") == 0) {
            if (!PC_Float_Parse(handle, &cgDC.Assets.shadowY)) {
                return qfalse;
            }
            continue;
        }

        if (Q_stricmp(token.string, "shadowColor") == 0) {
            if (!PC_Color_Parse(handle, &cgDC.Assets.shadowColor)) {
                return qfalse;
            }
            cgDC.Assets.shadowFadeClamp = cgDC.Assets.shadowColor[3];
            continue;
        }
    }
    return qfalse;
}

void CG_ParseMenu(const char* menuFile) {
    pc_token_t token;
    int handle;

    handle = trap_PC_LoadSource(menuFile);
    if (!handle)
        handle = trap_PC_LoadSource("ui/testhud.menu");
    if (!handle)
        return;

    while (1) {
        if (!trap_PC_ReadToken(handle, &token)) {
            break;
        }

        if (token.string[0] == '}') {
            break;
        }

        if (Q_stricmp(token.string, "assetGlobalDef") == 0) {
            if (CG_Asset_Parse(handle)) {
                continue;
            } else {
                break;
            }
        }

        if (Q_stricmp(token.string, "menudef") == 0) {
            Menu_New(handle);
        }
    }
    trap_PC_FreeSource(handle);
}

qboolean CG_Load_Menu(char** p) {
    char* token;

    token = COM_ParseExt(p, qtrue);

    if (token[0] != '{') {
        return qfalse;
    }

    while (1) {
        token = COM_ParseExt(p, qtrue);

        if (Q_stricmp(token, "}") == 0) {
            return qtrue;
        }

        if (!token[0]) {
            return qfalse;
        }

        CG_ParseMenu(token);
    }
    return qfalse;
}

char cg_hudListFile[MAX_QPATH];
int cg_hudMenuCount;
int cg_hudLoadCount;
qboolean cg_hudPainted;

void CG_LoadMenus(const char* menuFile) {
    char* token;
    char* p;
    int len, start;
    fileHandle_t f;
    static char buf[MAX_MENUDEFFILE];

    start = trap_Milliseconds();

    trap_Cvar_Update(&cg_hudFiles);
    cg_hudFilesModCount = cg_hudFiles.modificationCount;

    len = trap_FS_FOpenFile(menuFile, &f, FS_READ);
    Q_strncpyz(cg_hudListFile, menuFile, sizeof(cg_hudListFile));
    if (!f) {
        Com_Printf(S_COLOR_YELLOW "menu file not found: %s, using default\n", menuFile);
        len = trap_FS_FOpenFile("ui/hud.txt", &f, FS_READ);
        Q_strncpyz(cg_hudListFile, "ui/hud.txt", sizeof(cg_hudListFile));
        if (!f) {
            CG_Error(S_COLOR_RED "default menu file not found: ui/hud.txt, unable to continue!");
        }
    }

    if (len >= MAX_MENUDEFFILE) {
        trap_FS_FCloseFile(f);
        CG_Error(S_COLOR_RED "menu file too large: %s is %i, max allowed is %i", menuFile, len, MAX_MENUDEFFILE);
        return;
    }

    trap_FS_Read(buf, len, f);
    buf[len] = 0;
    trap_FS_FCloseFile(f);

    COM_Compress(buf);

    Menu_Reset();

    p = buf;

    while (1) {
        token = COM_ParseExt(&p, qtrue);
        if (!token[0]) {
            break;
        }

        if (Q_stricmp(token, "}") == 0) {
            break;
        }

        if (Q_stricmp(token, "loadmenu") == 0) {
            if (CG_Load_Menu(&p)) {
                continue;
            } else {
                break;
            }
        }
    }

    cg_hudMenuCount = Menu_Count();
    cg_hudLoadCount++;
    Com_Printf("UI menu load time = %d milli seconds\n", trap_Milliseconds() - start);
}

static qboolean CG_OwnerDrawHandleKey(int ownerDraw, int flags, float* special, int key) {
    return qfalse;
}

static int CG_FeederCount(float feederID) {
    int i, count;
    count = 0;
    if (feederID == FEEDER_REDTEAM_LIST) {
        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].team == TEAM_RED) {
                count++;
            }
        }
    } else if (feederID == FEEDER_BLUETEAM_LIST) {
        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].team == TEAM_BLUE) {
                count++;
            }
        }
    } else if (feederID == FEEDER_SCOREBOARD || feederID == FEEDER_ENDSCOREBOARD) {
        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].team != TEAM_SPECTATOR) {
                count++;
            }
        }
    } else if (feederID == FEEDER_REDTEAM_STATS) {
        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].team == TEAM_RED) count++;
        }
    } else if (feederID == FEEDER_BLUETEAM_STATS) {
        for (i = 0; i < cg.numScores; i++) {
            if (cg.scores[i].team == TEAM_BLUE) count++;
        }
    }
    return count;
}

extern menuDef_t* menuScoreboard;
extern menuDef_t* menuEndScoreboard;

static int CG_OwnScoreRow(void) {
    int row = 0;
    int i;

    if (cg.selectedScore < 0) {
        return -1;
    }
    for (i = 0; i < cg.selectedScore; i++) {
        if (cg.scores[i].team == cg.scores[cg.selectedScore].team) {
            row++;
        }
    }
    return row;
}

static void CG_ShowOwnScore(menuDef_t* menu, int feeder, int other) {
    qboolean fresh = cg.focusedFeeder != feeder ? qtrue : qfalse;
    int row = CG_OwnScoreRow();

    if (fresh || cg.focusedRow != row) {
        Menu_ShowFeederRow(menu, feeder, menu == menuEndScoreboard ? 0 : MAX(0, row));
    } else {
        Menu_ShowFeederRow(menu, feeder, -1);
    }
    if (other) {
        Menu_ShowFeederRow(menu, other, fresh ? 0 : -1);
    }
    cg.focusedFeeder = feeder;
    cg.focusedRow = row;
}

void CG_SetScoreSelection(void* p) {
    menuDef_t* menu = (menuDef_t*)p;
    playerState_t* ps = &cg.snap->ps;
    int i;

    if (ps->persistant[PERS_TEAM] == TEAM_SPECTATOR) {
        cg.selectedScore = -1;
    } else {
        for (i = 0; i < cg.numScores; i++) {
            if (ps->clientNum == cg.scores[i].client) {
                cg.selectedScore = i;
                break;
            }
        }
    }

    if (menu == NULL) {
        return;
    }

    if (cgs.gametype >= GT_TEAM) {
        int feeder = FEEDER_REDTEAM_LIST;
        int other = FEEDER_BLUETEAM_LIST;

        if (cg.selectedScore >= 0 && cg.scores[cg.selectedScore].team == TEAM_BLUE) {
            feeder = FEEDER_BLUETEAM_LIST;
            other = FEEDER_REDTEAM_LIST;
        }
        Menu_SetFeederSelection(menu, feeder, menu == menuEndScoreboard ? CG_OwnScoreRow() : cg.selectedScore, NULL);
        Menu_SetFeederSelection(menu, other, -1, NULL);
        CG_ShowOwnScore(menu, feeder, other);
    } else {
        Menu_SetFeederSelection(menu, FEEDER_SCOREBOARD, cg.selectedScore, NULL);
        CG_ShowOwnScore(menu, FEEDER_SCOREBOARD, 0);
    }
}

void CG_SetScoreboardSelection(void) {
    if (!cg.snap) {
        return;
    }
    CG_SetScoreSelection(cg.predictedPlayerState.pm_type == PM_INTERMISSION ? menuEndScoreboard : menuScoreboard);
}

static clientInfo_t* CG_InfoFromScoreIndex(int index, int team, int* scoreIndex) {
    int i, count;

    count = 0;
    for (i = 0; i < cg.numScores; i++) {
        if (team != -1 ? cg.scores[i].team != team : cg.scores[i].team == TEAM_SPECTATOR) {
            continue;
        }
        if (count == index) {
            *scoreIndex = i;
            return &cgs.clientinfo[cg.scores[i].client];
        }
        count++;
    }

    *scoreIndex = 0;
    return NULL;
}

static const char* CG_FormatDamage(int dmg) {
    if (dmg >= 10000) return va("%.0fk", (float)dmg / 1000.0f);
    if (dmg >= 1000) return va("%.1fk", (float)dmg / 1000.0f);
    return va("%d", dmg);
}

static const char* CG_FeederColumnsFfa(score_t* sp, clientInfo_t* info, int column, qhandle_t* handle) {
    switch (column) {
        case 6:
            return "";
        case 7:
            if (sp->score == -9999 || sp->score == -999) return "";
            return va("%d", sp->score);
        case 8:
            return va("%d/%d", sp->frags, sp->deaths);
        case 9:
            return CG_FormatDamage(sp->damageDone);
        case 10:
            if (sp->damageDone > 0 && sp->bestWeapon > 0 && sp->bestWeapon < WP_NUM_WEAPONS)
                *handle = cg_weapons[sp->bestWeapon].weaponIcon;
            return "";
        case 11:
            if (sp->damageDone > 0 && sp->bestWeapon > 0)
                return va("%d%%", sp->bestWeaponAccuracy);
            return "";
        case 12:
            return va("%4i", sp->time);
        case 13:
            return va("%4s", CG_PingString(sp->client, sp->ping));
    }
    return "";
}

static const char* CG_FeederColumnsTdm(score_t* sp, clientInfo_t* info, int column, qhandle_t* handle) {
    switch (column) {
        case 6:
            if (sp->score == -9999 || sp->score == -999) return "";
            return va("%d", sp->score);
        case 7:
            if (cgs.gametype == GT_FREEZE)
                return va("%d/%d", sp->frags, sp->deaths);
            return va("%d", sp->net);
        case 8:
            if (cgs.gametype == GT_FREEZE)
                return va("%d", sp->thaws);
            return CG_FormatDamage(sp->damageDone);
        case 9:
            return CG_PingString(sp->client, sp->ping);
    }
    return "";
}

static const char* CG_FeederColumnsCa(score_t* sp, clientInfo_t* info, int column, qhandle_t* handle) {
    switch (column) {
        case 6:
            if (sp->score == -9999 || sp->score == -999) return "";
            return va("%d", sp->score);
        case 7:
            return va("%d/%d", sp->frags, sp->deaths);
        case 8:
            return CG_FormatDamage(sp->damageDone);
        case 9:
            if (sp->damageDone > 0 && sp->bestWeapon > 0 && sp->bestWeapon < WP_NUM_WEAPONS)
                *handle = cg_weapons[sp->bestWeapon].weaponIcon;
            return "";
        case 10:
            if (sp->damageDone > 0 && sp->bestWeapon > 0)
                return va("%d%%", sp->bestWeaponAccuracy);
            return "";
        case 11:
            return CG_PingString(sp->client, sp->ping);
    }
    return "";
}

static const char* CG_FeederColumnsCtf(score_t* sp, clientInfo_t* info, int column, qhandle_t* handle) {
    switch (column) {
        case 6:
            if (sp->score == -9999 || sp->score == -999) return "";
            return va("%d", sp->score);
        case 7:
            return va("%d/%d", sp->frags, sp->deaths);
        case 8:
            return va("%d", sp->captures);
        case 9:
            return va("%d", sp->assistCount);
        case 10:
            return va("%d", sp->defendCount);
        case 11:
            return CG_PingString(sp->client, sp->ping);
    }
    return "";
}

static const char* CG_FeederItemTextRace(clientInfo_t* info, score_t* sp, int column, qhandle_t* handle) {
    switch (column) {
        case 0:
            *handle = CG_PlayerAvatar(info) ? info->avatar : info->modelIcon;
            return "";
        case 1:
            return "";
        case 2:
            if (cg.warmup) {
                *handle = (cg.snap->ps.stats[STAT_CLIENTS_READY] & (1 << sp->client))
                    ? trap_R_RegisterShader("ui/assets/score/arrowg")
                    : trap_R_RegisterShader("ui/assets/score/arrowr");
            }
            return "";
        case 3:
            return info->name;
        case 4:
            if (sp->score > 0 && sp->score != 0x7FFFFFFF)
                return va("%d:%02d.%03d", sp->score / 60000, (sp->score / 1000) % 60, sp->score % 1000);
            return "";
        case 5:
            return va("%4i", sp->time);
        case 6:
            return va("%4s", CG_PingString(sp->client, sp->ping));
    }
    return "";
}

static const char* CG_ScoreboardName(const char* name, int wide, int fit) {
    char full[40];
    char shortName[40];
    int len, i;

    if (CG_DrawTextWidth(name, 0.16f, 0, 0) < wide) {
        return name;
    }

    Q_strncpyz(full, name, sizeof(full));
    Q_strncpyz(shortName, full, sizeof(shortName));
    len = strlen(full);
    for (i = 0; i < len; i++) {
        Q_strncpyz(shortName, full, len - i);
        if (CG_DrawTextWidth(shortName, 0.16f, 0, 0) < fit) {
            break;
        }
    }
    Q_strncpyz(full, va("%s%s", shortName, "..."), sizeof(full));
    return va("%s", full);
}

static const char* CG_ClubName(const clientInfo_t* info, int wide, int fit) {
    return CG_ScoreboardName(info->name, wide, fit);
}

static const char* CG_FeederItemTextStats(float feederID, int index, int column, qhandle_t* handle) {
    int scoreIndex = 0;
    int team = (feederID == FEEDER_REDTEAM_STATS) ? TEAM_RED : TEAM_BLUE;
    clientInfo_t* info = CG_InfoFromScoreIndex(index, team, &scoreIndex);
    const score_t* sp = &cg.scores[scoreIndex];
    const int* st = cg.teamStats[scoreIndex].fields;

    if (!info || !info->infoValid || info->team == TEAM_SPECTATOR) {
        return "";
    }

    switch (column) {
        case 0:
            return CG_ClubName(info, 100, 92);
        case 1:
            if (sp->score == -9999 || sp->score == -999) {
                return "";
            }
            return va("^3%i", sp->score);
        case 2:
            return va("%i", sp->frags);
        case 3:
            return va("%i", sp->deaths - st[2] - st[0]);
    }

    switch (cgs.gametype) {
        case GT_TEAM:
        case GT_FREEZE:
            switch (column) {
                case 4: return va("%i", st[0]);
                case 5: return va("%i", st[1]);
                case 6: return va("%i", st[2]);
                case 7: return va("%i", sp->frags - sp->deaths - st[1] + st[2]);
                case 8: return va("%i", st[7]);
                case 9: return va("%i", st[8]);
                case 10: return va("%i%%", sp->accuracy);
                case 11: return va("%i", st[9]);
                case 12: return va("%i", st[11]);
                case 13: return va("%i", st[13]);
                case 14: return va("%i", st[15]);
                case 15: return va("%i", st[17]);
                case 16: return va("%i", st[18]);
                case 17: return va("%4i", sp->time);
            }
            break;
        case GT_CA:
            switch (column) {
                case 4: return va("%i", st[7]);
                case 5: return va("%i", st[8]);
                case 6: return va("%i%%", sp->accuracy);
                case 7: return va("%i", st[23]);
                case 8:
                case 9:
                case 10:
                case 11:
                case 12:
                case 13:
                case 14: return va("^3%i ^7%i%%", st[16 + column], st[32 + column]);
                case 15: return va("^3%i ^7%i%%", st[36], st[52]);
                case 16: return va("%4i", sp->time);
            }
            break;
        case GT_CTF:
        case GT_1FCTF:
        case GT_HARVESTER:
        case GT_DOMINATION:
        case GT_AD:
            switch (column) {
                case 4: return va("%i", st[0]);
                case 5: return va("%i", sp->frags - sp->deaths);
                case 6: return va("%i", st[7]);
                case 7: return va("%i", st[8]);
                case 8: return va("%i%%", sp->accuracy);
                case 9: return va("%i", st[9]);
                case 10: return va("%i", st[11]);
                case 11: return va("%i", st[13]);
                case 12: return va("%i", st[15]);
                case 13: return va("%i", st[17]);
                case 14: return va("%i", st[18]);
                case 15: return va("%i", st[19]);
                case 16: return va("%i", st[20]);
                case 17: return va("%i", st[21]);
                case 18: return va("%4i", sp->time);
            }
            break;
        default:
            break;
    }
    return "";
}

static qhandle_t CG_ScorePowerupIcon(int clientNum) {
    int powerups = CG_ClientPowerups(clientNum);
    int i;

    for (i = 1; i < 17; i++) {
        if ((powerups & (1 << i)) && i != 9 && i != 15) {
            const gitem_t* item = BG_FindItemForPowerup((powerup_t)i);

            if (item) {
                return trap_R_RegisterShader(item->icon);
            }
        }
    }
    return 0;
}

static const char* CG_FeederItemText(float feederID, int index, int column, qhandle_t* handle) {
    int scoreIndex = 0;
    clientInfo_t* info = NULL;
    int team = -1;
    score_t* sp = NULL;

    *handle = -1;

    if (feederID == FEEDER_REDTEAM_STATS || feederID == FEEDER_BLUETEAM_STATS) {
        return CG_FeederItemTextStats(feederID, index, column, handle);
    }

    if (feederID == FEEDER_REDTEAM_LIST) {
        team = TEAM_RED;
    } else if (feederID == FEEDER_BLUETEAM_LIST) {
        team = TEAM_BLUE;
    }

    info = CG_InfoFromScoreIndex(index, team, &scoreIndex);
    sp = &cg.scores[scoreIndex];

    if (!info || !info->infoValid) return "";

    if (cgs.gametype == GT_RACE && team == -1) {
        return CG_FeederItemTextRace(info, sp, column, handle);
    }

    switch (column) {
        case 0:
            *handle = CG_PlayerAvatar(info) ? info->avatar : info->modelIcon;
            return "";
        case 1:
            if (info->steamId && trap_VoiceIsIgnored(info->steamId)) {
                *handle = cgs.media.scoreMutedShader;
            } else if (info->talking) {
                *handle = cgs.media.scoreSpeakingShader;
            }
            return "";
        case 2:
            return "";
        case 3: {
            qhandle_t powerup;

            if (cg.warmup || cg.snap->ps.pm_type == PM_INTERMISSION) {
                *handle = (cg.snap->ps.stats[STAT_CLIENTS_READY] & (1 << sp->client))
                    ? trap_R_RegisterShader("ui/assets/score/arrowg")
                    : trap_R_RegisterShader("ui/assets/score/arrowr");
                return "";
            }
            powerup = CG_ScorePowerupIcon(sp->client);
            if (powerup) {
                *handle = powerup;
                return "";
            }
            if (team != -1 && BG_IsRoundBasedGameType(cgs.gametype) && sp->alive >= 1) {
                *handle = trap_R_RegisterShader(team == TEAM_RED ? "ui/assets/score/ca_arrow_red"
                                                                 : "ui/assets/score/ca_arrow_blue");
                return "";
            }
            return " ";
        }
        case 4:
            *handle = CG_CountryFlagShader(info->country);
            return "";
        case 5:
            if (team != -1) {
                switch (cgs.gametype) {
                    case GT_TEAM:
                    case GT_FREEZE:
                        return CG_ClubName(info, 100, 92);
                    case GT_CA:
                        return CG_ClubName(info, 70, 62);
                    case GT_CTF:
                    case GT_1FCTF:
                    case GT_HARVESTER:
                    case GT_DOMINATION:
                    case GT_AD:
                        return CG_ClubName(info, 74, 66);
                    default:
                        break;
                }
            }
            return info->name;
    }

    if (team != -1) {
        switch (cgs.gametype) {
            case GT_TEAM:
            case GT_FREEZE:
                return CG_FeederColumnsTdm(sp, info, column, handle);
            case GT_CA:
                return CG_FeederColumnsCa(sp, info, column, handle);
            case GT_CTF:
            case GT_1FCTF:
            case GT_HARVESTER:
            case GT_DOMINATION:
            case GT_AD:
                return CG_FeederColumnsCtf(sp, info, column, handle);
            default:
                return CG_FeederColumnsFfa(sp, info, column, handle);
        }
    }

    return CG_FeederColumnsFfa(sp, info, column, handle);
}

static qhandle_t CG_FeederItemImage(float feederID, int index) {
    return 0;
}

static qhandle_t CG_FeederItemPrefix(float feederID, int index, int column) {
    return 0;
}

static qhandle_t CG_FeederItemBadge(float feederID, int index, int column) {
    int scoreIndex = 0;
    int team = -1;
    clientInfo_t* info;

    if (column != 0 || feederID == FEEDER_REDTEAM_STATS || feederID == FEEDER_BLUETEAM_STATS) {
        return 0;
    }
    if (feederID == FEEDER_REDTEAM_LIST) {
        team = TEAM_RED;
    } else if (feederID == FEEDER_BLUETEAM_LIST) {
        team = TEAM_BLUE;
    }
    info = CG_InfoFromScoreIndex(index, team, &scoreIndex);
    return (info && info->infoValid) ? CG_QzBadge(info) : 0;
}

static void CG_FeederSelection(float feederID, int index) {
    itemDef_t* list;
    itemDef_t* other;
    qboolean intermission;
    int team, i, count;

    if (index == -1) {
        return;
    }

    if (cgs.gametype < GT_TEAM) {
        cg.selectedScore = index;
        return;
    }

    team = (feederID == FEEDER_REDTEAM_LIST) ? TEAM_RED : TEAM_BLUE;
    intermission = cg.predictedPlayerState.pm_type == PM_INTERMISSION ? qtrue : qfalse;

    count = 0;
    for (i = 0; i < cg.numScores; i++) {
        if (cg.scores[i].team != team) {
            continue;
        }
        if (intermission) {
            if (index == count) {
                cg.selectedScore = i;
            }
        } else if (index >= 0 && index < MAX_CLIENTS && cg.scores[i].client == cg.scores[index].client) {
            index = count;
        }
        count++;
    }

    list = Menu_FindItemByName(menuScoreboard, (team == TEAM_BLUE) ? "playerlistBLUE" : "playerlistRED");
    other = Menu_FindItemByName(menuEndScoreboard, (team == TEAM_BLUE) ? "playerlistRED" : "playerlistBLUE");
    if (list && !intermission) {
        list->cursorPos = index;
    }
    if (other) {
        other->cursorPos = -1;
    }
}

static float CG_Cvar_Get(const char* cvar) {
    char buff[128];
    memset(buff, 0, sizeof(buff));
    trap_Cvar_VariableStringBuffer(cvar, buff, sizeof(buff));
    return atof(buff);
}

void CG_Text_PaintWithCursor(float x, float y, float scale, vec4_t color, const char* text, int cursorPos, char cursor, int limit, int style) {
    CG_Text_Paint(x, y, scale, color, text, 0, limit, style);
}

static int CG_OwnerDrawWidth(int ownerDraw, float scale) {
    switch (ownerDraw) {
        case CG_GAME_TYPE:
            return CG_DrawTextWidth(CG_GameTypeString(), scale, 0, 0);
        case CG_GAME_STATUS:
            return CG_DrawTextWidth(CG_GetGameStatusText(), scale, 0, 0);
        case CG_MATCH_STATUS:
            return CG_DrawTextWidth(CG_GetMatchStatusText(), scale, 0, 0);
        case CG_KILLER:
            return CG_DrawTextWidth(CG_GetKillerText(), scale, 0, 0);
    }
    return 0;
}

static int CG_PlayCinematic(const char* name, float x, float y, float w, float h) {
    return trap_CIN_PlayCinematic(name, x, y, w, h, CIN_loop);
}

static void CG_StopCinematic(int handle) {
    trap_CIN_StopCinematic(handle);
}

static void CG_DrawCinematic(int handle, float x, float y, float w, float h) {
    trap_CIN_SetExtents(handle, x, y, w, h);
    trap_CIN_DrawCinematic(handle);
}

static void CG_RunCinematicFrame(int handle) {
    trap_CIN_RunCinematic(handle);
}

static void CG_DC_ExecuteText(int exec_when, const char* text) {
    (void)exec_when;
    trap_SendConsoleCommand(text);
}

static void CG_DC_SetOverstrikeMode(qboolean b) {
    (void)b;
}

static qboolean CG_DC_GetOverstrikeMode(void) {
    return qfalse;
}

static void CG_DC_SetBinding(int keynum, const char* binding) {
    (void)keynum;
    (void)binding;
}

static void CG_DC_GetBindingBuf(int keynum, char* buf, int buflen) {
    (void)keynum;
    if (buf && buflen > 0) {
        buf[0] = 0;
    }
}

static void CG_DC_Pause(qboolean b) {
    (void)b;
}

void CG_LoadHudMenu(void) {
    char buff[1024];
    const char* hudSet;

    cgDC.registerShaderNoMip = &trap_R_RegisterShaderNoMip;
    cgDC.setColor = &trap_R_SetColor;
    cgDC.drawHandlePic = &CG_DrawPic;
    cgDC.drawStretchPic = &trap_R_DrawStretchPic;
    cgDC.drawText = &CG_DrawText_DC;
    cgDC.textWidth = &CG_TextWidth_DC;
    cgDC.textHeight = &CG_TextHeight_DC;
    cgDC.registerModel = &trap_R_RegisterModel;
    cgDC.modelBounds = &trap_R_ModelBounds;
    cgDC.shaderImageSize = &trap_R_ShaderImageSize;
    cgDC.fillRect = &CG_FillRect;
    cgDC.drawRect = &CG_DrawRect;
    cgDC.drawSides = &CG_DrawSides;
    cgDC.drawTopBottom = &CG_DrawTopBottom;
    cgDC.clearScene = &trap_R_ClearScene;
    cgDC.addRefEntityToScene = &trap_R_AddRefEntityToScene;
    cgDC.renderScene = &trap_R_RenderScene;
    cgDC.registerFont = &trap_R_RegisterFont;
    cgDC.ownerDrawItem = &CG_OwnerDraw;
    cgDC.getValue = &CG_GetValue;
    cgDC.ownerDrawVisible = &CG_OwnerDrawVisible;
    cgDC.runScript = &CG_RunMenuScript;
    cgDC.getTeamColor = &CG_GetTeamColor;
    cgDC.setCVar = trap_Cvar_Set;
    cgDC.getCVarString = CG_HudCvarString;
    cgDC.getCVarValue = CG_Cvar_Get;
    cgDC.drawTextWithCursor = &CG_DrawTextWithCursor_DC;
    cgDC.setOverstrikeMode = &CG_DC_SetOverstrikeMode;
    cgDC.getOverstrikeMode = &CG_DC_GetOverstrikeMode;
    cgDC.startLocalSound = &trap_S_StartLocalSound;
    cgDC.ownerDrawHandleKey = &CG_OwnerDrawHandleKey;
    cgDC.feederCount = &CG_FeederCount;
    cgDC.feederItemImage = &CG_FeederItemImage;
    cgDC.feederItemPrefix = &CG_FeederItemPrefix;
    cgDC.feederItemBadge = &CG_FeederItemBadge;
    cgDC.feederItemText = &CG_FeederItemText;
    cgDC.feederSelection = &CG_FeederSelection;
    cgDC.setBinding = &CG_DC_SetBinding;
    cgDC.getBindingBuf = &CG_DC_GetBindingBuf;
    cgDC.keynumToStringBuf = &trap_Key_KeynumToStringBuf;
    cgDC.executeText = &CG_DC_ExecuteText;
    cgDC.Error = &Com_Error;
    cgDC.Print = &Com_Printf;
    cgDC.ownerDrawWidth = &CG_OwnerDrawWidth;
    cgDC.Pause = &CG_DC_Pause;
    cgDC.registerSound = &trap_S_RegisterSound;
    cgDC.startBackgroundTrack = &trap_S_StartBackgroundTrack;
    cgDC.stopBackgroundTrack = &trap_S_StopBackgroundTrack;
    cgDC.playCinematic = &CG_PlayCinematic;
    cgDC.stopCinematic = &CG_StopCinematic;
    cgDC.drawCinematic = &CG_DrawCinematic;
    cgDC.runCinematicFrame = &CG_RunCinematicFrame;
    cgDC.setWidescreen = &CG_SetWidescreen;

    Init_Display(&cgDC);

    Menu_Reset();

    trap_Cvar_VariableStringBuffer("cg_hudFiles", buff, sizeof(buff));
    hudSet = buff;
    if (hudSet[0] == '\0') {
        hudSet = "ui/hud.txt";
    }

    CG_LoadMenus(hudSet);

    CG_ParseMenu("ui/intro.menu");
    CG_ParseMenu("ui/ingamescoreteam.menu");
    CG_ParseMenu("ui/ingamescorenoteam.menu");
    CG_ParseMenu("ui/endscoreteam.menu");
    CG_ParseMenu("ui/endscorenoteam.menu");
    CG_ParseMenu("ui/spectator.menu");
    CG_ParseMenu("ui/spectator_follow.menu");
    CG_ParseMenu("ui/comp_spectator.menu");
    CG_ParseMenu("ui/comp_spectator_follow.menu");
    CG_ParseMenu("ui/ingamestats.menu");

    CG_ParseMenu("ui/ingame_scoreboard_ffa.menu");
    CG_ParseMenu("ui/ingame_scoreboard_duel.menu");
    CG_ParseMenu("ui/ingame_scoreboard_race.menu");
    CG_ParseMenu("ui/ingame_scoreboard_tdm.menu");
    CG_ParseMenu("ui/ingame_scoreboard_ca.menu");
    CG_ParseMenu("ui/ingame_scoreboard_ctf.menu");
    CG_ParseMenu("ui/ingame_scoreboard_1fctf.menu");
    CG_ParseMenu("ui/ingame_scoreboard_har.menu");
    CG_ParseMenu("ui/ingame_scoreboard_ft.menu");
    CG_ParseMenu("ui/ingame_scoreboard_dom.menu");
    CG_ParseMenu("ui/ingame_scoreboard_ad.menu");
    CG_ParseMenu("ui/ingame_scoreboard_rr.menu");

    CG_ParseMenu("ui/end_scoreboard_ffa.menu");
    CG_ParseMenu("ui/end_scoreboard_duel.menu");
    CG_ParseMenu("ui/end_scoreboard_race.menu");
    CG_ParseMenu("ui/end_scoreboard_tdm.menu");
    CG_ParseMenu("ui/end_scoreboard_ca.menu");
    CG_ParseMenu("ui/end_scoreboard_ctf.menu");
    CG_ParseMenu("ui/end_scoreboard_1fctf.menu");
    CG_ParseMenu("ui/end_scoreboard_har.menu");
    CG_ParseMenu("ui/end_scoreboard_ft.menu");
    CG_ParseMenu("ui/end_scoreboard_dom.menu");
    CG_ParseMenu("ui/end_scoreboard_ad.menu");
    CG_ParseMenu("ui/end_scoreboard_rr.menu");

    CG_CacheMenus();
}

void CG_AssetCache(void) {
    cgDC.Assets.gradientBar = trap_R_RegisterShaderNoMip(ASSET_GRADIENTBAR);
    cgDC.Assets.fxBasePic = trap_R_RegisterShaderNoMip(ART_FX_BASE);
    cgDC.Assets.fxPic[0] = trap_R_RegisterShaderNoMip(ART_FX_RED);
    cgDC.Assets.fxPic[1] = trap_R_RegisterShaderNoMip(ART_FX_YELLOW);
    cgDC.Assets.fxPic[2] = trap_R_RegisterShaderNoMip(ART_FX_GREEN);
    cgDC.Assets.fxPic[3] = trap_R_RegisterShaderNoMip(ART_FX_TEAL);
    cgDC.Assets.fxPic[4] = trap_R_RegisterShaderNoMip(ART_FX_BLUE);
    cgDC.Assets.fxPic[5] = trap_R_RegisterShaderNoMip(ART_FX_CYAN);
    cgDC.Assets.fxPic[6] = trap_R_RegisterShaderNoMip(ART_FX_WHITE);
    cgDC.Assets.scrollBar = trap_R_RegisterShaderNoMip(ASSET_SCROLLBAR);
    cgDC.Assets.scrollBarArrowDown = trap_R_RegisterShaderNoMip(ASSET_SCROLLBAR_ARROWDOWN);
    cgDC.Assets.scrollBarArrowUp = trap_R_RegisterShaderNoMip(ASSET_SCROLLBAR_ARROWUP);
    cgDC.Assets.scrollBarArrowLeft = trap_R_RegisterShaderNoMip(ASSET_SCROLLBAR_ARROWLEFT);
    cgDC.Assets.scrollBarArrowRight = trap_R_RegisterShaderNoMip(ASSET_SCROLLBAR_ARROWRIGHT);
    cgDC.Assets.scrollBarThumb = trap_R_RegisterShaderNoMip(ASSET_SCROLL_THUMB);
    cgDC.Assets.sliderBar = trap_R_RegisterShaderNoMip(ASSET_SLIDER_BAR);
    cgDC.Assets.sliderThumb = trap_R_RegisterShaderNoMip(ASSET_SLIDER_THUMB);
}

void CG_ReadResolution(void) {
    float width43;

    trap_GetGlconfig(&cgs.glconfig);
    cgs.screenXScale = cgs.glconfig.vidWidth / (float)SCREEN_WIDTH;
    cgs.screenYScale = cgs.glconfig.vidHeight / (float)SCREEN_HEIGHT;

    width43 = 4.0f * cgs.glconfig.vidHeight / 3.0f;
    if ((float)cgs.glconfig.vidWidth > width43) {
        cgs.widescreenBias = ((float)cgs.glconfig.vidWidth - width43) * 0.5f;
    } else {
        cgs.widescreenBias = 0.0f;
    }
}

void CG_Init(int serverMessageNum, int serverCommandSequence, int clientNum) {
    const char* s;

    CG_RagdollReset();
    memset(&cgs, 0, sizeof(cgs));
    memset(&cg, 0, sizeof(cg));
    memset(cg_entities, 0, sizeof(cg_entities));
    memset(cg_weapons, 0, sizeof(cg_weapons));
    memset(cg_items, 0, sizeof(cg_items));

    cg.clientNum = clientNum;
    cg.race.nextCheckpointEnt = -1;
    cg.race.nextNextCheckpointEnt = -1;
    cg.autoFollowClient = -1;
    CG_ClearChat();

    cgs.processedSnapshotNum = serverMessageNum;
    cgs.serverCommandSequence = serverCommandSequence;

    cgs.media.charsetShader = trap_R_RegisterShader("gfx/2d/bigchars");
    cgs.media.whiteShader = trap_R_RegisterShader("white");
    cgs.media.modifiedShader = trap_R_RegisterShaderNoMip("icons/modified.tga");
    cgs.media.charsetProp = trap_R_RegisterShaderNoMip("menu/art/font1_prop.png");
    cgs.media.charsetPropGlow = trap_R_RegisterShaderNoMip("menu/art/font1_prop_glo.png");
    cgs.media.charsetPropB = trap_R_RegisterShaderNoMip("menu/art/font2_prop.png");

    trap_R_RegisterFont("fonts/notosans-regular.ttf", 48, &cgDC.Assets.textFont);
    trap_R_RegisterFont("fonts/droidsansmono.ttf", 32, &cgDC.Assets.smallFont);
    trap_R_RegisterFont("fonts/handelgothic.ttf", 96, &cgDC.Assets.bigFont);
    cgDC.Assets.fontRegistered = qtrue;

    memcpy(&cgDC.Assets.extraFonts[0], &cgDC.Assets.textFont, sizeof(fontInfo_t));
    memcpy(&cgDC.Assets.extraFonts[1], &cgDC.Assets.bigFont, sizeof(fontInfo_t));
    memcpy(&cgDC.Assets.extraFonts[2], &cgDC.Assets.smallFont, sizeof(fontInfo_t));

    cgs.media.loadingbackShader = trap_R_RegisterShaderNoMip("levelshots/loadingback.jpg");
    cgs.media.gtBackgroundShader = trap_R_RegisterShaderNoMip("ui/assets/main_menu/gt_background.png");
    cgs.media.qlLogoShader = trap_R_RegisterShaderNoMip("ui/assets/main_menu/ql_logo.png");
    cgs.media.logoBackgroundShader = trap_R_RegisterShaderNoMip("ui/assets/main_menu/logo_background.png");
    cgs.media.backscreenSmokeShader = trap_R_RegisterShaderNoMip("ui/assets/backscreen_smoke.jpg");

    cg.speedBarColor1[0] = 0.0f; cg.speedBarColor1[1] = 1.0f;
    cg.speedBarColor1[2] = 0.0f; cg.speedBarColor1[3] = 1.0f;
    cg.speedBarColor2[0] = 1.0f; cg.speedBarColor2[1] = 1.0f;
    cg.speedBarColor2[2] = 0.0f; cg.speedBarColor2[3] = 1.0f;

    CG_RegisterCvars();
    CG_InitColorWheel();
    CG_SpawnPeekInit();

    trap_Cvar_Set("ui_mainmenu", "0");
    trap_Cvar_Set("ui_intermission", "0");
    trap_Cvar_Set("ui_warmup", "0");

    CG_InitConsoleCommands();

    cg.weaponSelect = WP_MACHINEGUN;

    cgs.redflag = cgs.blueflag = -1;
    cgs.flagStatus = -1;

    CG_ReadResolution();

    trap_GetGameState(&cgs.gameState);

    s = CG_ConfigString(CS_GAME_VERSION);
    if (strcmp(s, GAME_VERSION)) {
        CG_Error("Client/Server game mismatch: %s/%s", GAME_VERSION, s);
    }

    cgs.svCheats = (Info_ValueForKey(CG_ConfigString(CS_SYSTEMINFO), "sv_cheats")[0] == '1');

    s = CG_ConfigString(CS_LEVEL_START_TIME);
    cgs.levelStartTime = atoi(s);

    cg.loading = qtrue;

    CG_ParseServerinfo();
    CG_ParseConfigParams();
    CG_ParseWeaponInfo();
    cgs.customSettings = atoi(CG_ConfigString(CS_CUSTOM_SETTINGS));

    CG_LoadingString("collision map");

    trap_CM_LoadMap(cgs.mapname);

    String_Init();

    cg.loadingStage++;

    CG_LoadingString("sounds");

    CG_RegisterSounds();
    cg_announcerModCount = cg_announcer.modificationCount;
    cg.loadingStage++;

    CG_LoadingString("graphics");

    CG_RegisterGraphics();
    cg.loadingStage++;

    CG_LoadingString("clients");

    CG_RegisterClients();
    cg.loadingStage++;

    {
        int weapon;

        for (weapon = WP_GAUNTLET; weapon < WP_NUM_WEAPONS; weapon++) {
            qboolean listed = cg_weapons[weapon].listed;

            CG_RegisterWeapon(weapon);
            cg_weapons[weapon].listed = listed;
        }
    }
    ownWeaponSounds = cg_ownWeaponSounds.integer;
    CG_RegisterOwnWeaponSounds();
    enemySoundsModCount = cg_forceEnemySounds.modificationCount;
    CG_RegisterEnemySounds();

    if (trap_Cvar_VariableValue("com_build") != 0) {
        trap_S_RegisterSound("sound/vo/crash/39a.wav", qfalse);
        trap_S_RegisterSound("sound/vo/crash/41a.wav", qfalse);
        trap_S_RegisterSound("sound/vo/crash/40b.wav", qfalse);
    }

    CG_AssetCache();
    CG_LoadHudMenu();

    cg.loading = qfalse;

    CG_InitLocalEntities();

    CG_InitMarkPolys();

    cg.infoScreenText[0] = 0;

    CG_SetConfigValues();

    CG_CacheCountryFlags();

    CG_RagdollLoad();

    CG_StartMusic();

    CG_LoadingString("");

    CG_InitTeamChat();

    CG_ShaderStateChanged();

    trap_S_ClearLoopingSounds(qtrue);

    cg.showJoinMenu = qtrue;
}

void CG_Shutdown(void) {
    CG_RagdollShutdown();
    trap_Cvar_Set("cg_weaponAvailability", "0");
}
