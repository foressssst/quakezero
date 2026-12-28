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
#include "client.h"

char* svc_strings[256] = {
    "svc_bad",

    "svc_nop",
    "svc_gamestate",
    "svc_configstring",
    "svc_baseline",
    "svc_serverCommand",
    "svc_download",
    "svc_snapshot",
    "svc_EOF",
    "svc_voipSpeex",
    "svc_voipOpus",
};

void SHOWNET(msg_t* msg, char* s) {
    if (cl_shownet->integer >= 2) {
        Com_Printf("%3i:%s\n", msg->readcount - 1, s);
    }
}

void CL_DeltaEntity(msg_t* msg, clSnapshot_t* frame, int newnum, entityState_t* old, qboolean unchanged) {
    entityState_t* state;

    state = &cl.parseEntities[cl.parseEntitiesNum & (MAX_PARSE_ENTITIES - 1)];

    if (unchanged) {
        *state = *old;
    } else {
        MSG_ReadDeltaEntity(msg, old, state, newnum);
    }

    if (state->number == (MAX_GENTITIES - 1)) {
        return;
    }
    cl.parseEntitiesNum++;
    frame->numEntities++;
}

void CL_ParsePacketEntities(msg_t* msg, clSnapshot_t* oldframe, clSnapshot_t* newframe) {
    int newnum;
    entityState_t* oldstate;
    int oldindex, oldnum;

    newframe->parseEntitiesNum = cl.parseEntitiesNum;
    newframe->numEntities = 0;

    oldindex = 0;
    oldstate = NULL;
    if (!oldframe) {
        oldnum = 99999;
    } else {
        if (oldindex >= oldframe->numEntities) {
            oldnum = 99999;
        } else {
            oldstate = &cl.parseEntities[(oldframe->parseEntitiesNum + oldindex) & (MAX_PARSE_ENTITIES - 1)];
            oldnum = oldstate->number;
        }
    }

    while (1) {
        newnum = MSG_ReadBits(msg, GENTITYNUM_BITS);

        if (newnum == (MAX_GENTITIES - 1)) {
            break;
        }

        if (msg->readcount > msg->cursize) {
            Com_Error(ERR_DROP, "CL_ParsePacketEntities: end of message");
        }

        while (oldnum < newnum) {
            if (cl_shownet->integer == 3) {
                Com_Printf("%3i:  unchanged: %i\n", msg->readcount, oldnum);
            }
            CL_DeltaEntity(msg, newframe, oldnum, oldstate, qtrue);

            oldindex++;

            if (oldindex >= oldframe->numEntities) {
                oldnum = 99999;
            } else {
                oldstate = &cl.parseEntities[(oldframe->parseEntitiesNum + oldindex) & (MAX_PARSE_ENTITIES - 1)];
                oldnum = oldstate->number;
            }
        }
        if (oldnum == newnum) {
            if (cl_shownet->integer == 3) {
                Com_Printf("%3i:  delta: %i\n", msg->readcount, newnum);
            }
            CL_DeltaEntity(msg, newframe, newnum, oldstate, qfalse);

            oldindex++;

            if (oldindex >= oldframe->numEntities) {
                oldnum = 99999;
            } else {
                oldstate = &cl.parseEntities[(oldframe->parseEntitiesNum + oldindex) & (MAX_PARSE_ENTITIES - 1)];
                oldnum = oldstate->number;
            }
            continue;
        }

        if (oldnum > newnum) {
            if (cl_shownet->integer == 3) {
                Com_Printf("%3i:  baseline: %i\n", msg->readcount, newnum);
            }
            CL_DeltaEntity(msg, newframe, newnum, &cl.entityBaselines[newnum], qfalse);
            continue;
        }
    }

    while (oldnum != 99999) {
        if (cl_shownet->integer == 3) {
            Com_Printf("%3i:  unchanged: %i\n", msg->readcount, oldnum);
        }
        CL_DeltaEntity(msg, newframe, oldnum, oldstate, qtrue);

        oldindex++;

        if (oldindex >= oldframe->numEntities) {
            oldnum = 99999;
        } else {
            oldstate = &cl.parseEntities[(oldframe->parseEntitiesNum + oldindex) & (MAX_PARSE_ENTITIES - 1)];
            oldnum = oldstate->number;
        }
    }
}

void CL_ParseSnapshot(msg_t* msg) {
    int len;
    clSnapshot_t* old;
    clSnapshot_t newSnap;
    int deltaNum;
    int oldMessageNum;
    int i, packetNum;

    Com_Memset(&newSnap, 0, sizeof(newSnap));

    newSnap.serverCommandNum = clc.serverCommandSequence;

    newSnap.serverTime = MSG_ReadLong(msg);

    cl_paused->modified = 0;

    newSnap.messageNum = clc.serverMessageSequence;

    deltaNum = MSG_ReadByte(msg);
    if (!deltaNum) {
        newSnap.deltaNum = -1;
    } else {
        newSnap.deltaNum = newSnap.messageNum - deltaNum;
    }
    newSnap.snapFlags = MSG_ReadByte(msg);

    if (newSnap.deltaNum <= 0) {
        newSnap.valid = qtrue;
        old = NULL;
        clc.demowaiting = qfalse;
    } else {
        old = &cl.snapshots[newSnap.deltaNum & PACKET_MASK];
        if (!old->valid) {
            Com_Printf("Delta from invalid frame (not supposed to happen!).\n");
        } else if (old->messageNum != newSnap.deltaNum) {
            Com_Printf("Delta frame too old.\n");
        } else if (cl.parseEntitiesNum - old->parseEntitiesNum > MAX_PARSE_ENTITIES - MAX_SNAPSHOT_ENTITIES) {
            Com_Printf("Delta parseEntitiesNum too old.\n");
        } else {
            newSnap.valid = qtrue;
        }
    }

    len = MSG_ReadByte(msg);

    if (len > sizeof(newSnap.areamask)) {
        Com_Error(ERR_DROP, "CL_ParseSnapshot: Invalid size %d for areamask", len);
        return;
    }

    MSG_ReadData(msg, &newSnap.areamask, len);

    SHOWNET(msg, "playerstate");
    if (old) {
        MSG_ReadDeltaPlayerstate(msg, &old->ps, &newSnap.ps);
    } else {
        MSG_ReadDeltaPlayerstate(msg, NULL, &newSnap.ps);
    }

    SHOWNET(msg, "packet entities");
    CL_ParsePacketEntities(msg, old, &newSnap);

    if (!newSnap.valid) {
        return;
    }

    oldMessageNum = cl.snap.messageNum + 1;

    if (newSnap.messageNum - oldMessageNum >= PACKET_BACKUP) {
        oldMessageNum = newSnap.messageNum - (PACKET_BACKUP - 1);
    }
    for (; oldMessageNum < newSnap.messageNum; oldMessageNum++) {
        cl.snapshots[oldMessageNum & PACKET_MASK].valid = qfalse;
    }

    if (cl.snap.valid && ((newSnap.snapFlags ^ cl.snap.snapFlags) & SNAPFLAG_SERVERCOUNT)) {
        cl.serverRestarted = qtrue;
    }

    cl.snap = newSnap;
    cl.snap.ping = 999;
    for (i = 0; i < PACKET_BACKUP; i++) {
        packetNum = (clc.netchan.outgoingSequence - 1 - i) & PACKET_MASK;
        if (cl.snap.ps.commandTime >= cl.outPackets[packetNum].p_serverTime) {
            cl.snap.ping = cls.realtime - cl.outPackets[packetNum].p_realtime;
            break;
        }
    }
    cl.snapshots[cl.snap.messageNum & PACKET_MASK] = cl.snap;

    if (cl_shownet->integer == 3) {
        Com_Printf("   snapshot:%i  delta:%i  ping:%i\n", cl.snap.messageNum,
                   cl.snap.deltaNum, cl.snap.ping);
    }

    cl.newSnapshots = qtrue;

    CL_ReplaySnapshot();
}

int cl_connectedToPureServer;
int cl_connectedToCheatServer;

void CL_SystemInfoChanged(void) {
    char* systemInfo;
    const char *s, *t;
    char key[BIG_INFO_KEY];
    char value[BIG_INFO_VALUE];
    qboolean gameSet;
    int flags;

    systemInfo =cl.gameState.stringData + cl.gameState.stringOffsets[CS_SYSTEMINFO];
    cl.serverId = atoi(Info_ValueForKey(systemInfo, "sv_serverid"));

    if (clc.demoplaying) {
        return;
    }

    s = Info_ValueForKey(systemInfo, "sv_cheats");
    cl_connectedToCheatServer = atoi(s);
    if (!cl_connectedToCheatServer) {
        Cvar_SetCheatState();
    }

    s = Info_ValueForKey(systemInfo, "sv_paks");
    t = Info_ValueForKey(systemInfo, "sv_pakNames");
    FS_PureServerSetLoadedPaks(s, t);

    s = Info_ValueForKey(systemInfo, "sv_referencedPaks");
    t = Info_ValueForKey(systemInfo, "sv_referencedPakNames");
    FS_PureServerSetReferencedPaks(s, t);

    gameSet = qfalse;
    s = systemInfo;
    while (s) {
        Info_NextPair(&s, key, value);
        if (!key[0]) {
            break;
        }

        if (!Q_stricmp(key, "fs_game")) {
            if (FS_InvalidGameDir(value)) {
                Com_Printf(S_COLOR_YELLOW "WARNING: Server sent invalid fs_game value %s\n", value);
                continue;
            }
            if (!Q_stricmp(value, BASEGAME_DIR_RETAIL)) {
                value[0] = '\0';
            }

            gameSet = qtrue;
        }
        if (!Q_stricmp(key, "cl_updateVersion") || !Q_stricmp(key, "cl_updateName")) {
            continue;
        }

        flags = Cvar_Flags(key);
        if (flags == CVAR_NONEXISTENT) {
            Cvar_Get(key, value, CVAR_USER_CREATED | CVAR_SERVER_CREATED);
            continue;
        }
        if (!(flags & (CVAR_SYSTEMINFO | CVAR_SERVER_CREATED)) && Q_stricmp(key, "g_training") &&
            Q_stricmp(key, "g_skipTrainingEnable")) {
            Com_Printf(S_COLOR_YELLOW "WARNING: server is not allowed to set %s=%s\n", key, value);
            continue;
        }

        Cvar_Set(key, value);
    }
    if (!gameSet && *Cvar_VariableString("fs_game")) {
        Cvar_Set("fs_game", "");
    }
    cl_connectedToPureServer = Cvar_VariableValue("sv_pure");
}

static void CL_ParseServerInfo(void) {
    const char* serverInfo;

    serverInfo = cl.gameState.stringData + cl.gameState.stringOffsets[CS_SERVERINFO];

    clc.sv_allowDownload = atoi(Info_ValueForKey(serverInfo,
                                                 "sv_allowDownload"));
    Q_strncpyz(clc.sv_dlURL,
               Info_ValueForKey(serverInfo, "sv_dlURL"),
               sizeof(clc.sv_dlURL));
}

static void CL_ExecGametypeConfig(void) {
    static const char* const names[] = {"ffa", "duel", "race", "tdm", "ca", "ctf", "1f", "ob", "har", "ft", "dom", "ad", "rr"};
    const char* info;
    char name[MAX_QPATH];
    int gametype;

    if (!cl_gametypeConfig->integer) {
        return;
    }
    info = cl.gameState.stringData + cl.gameState.stringOffsets[CS_SERVERINFO];
    gametype = atoi(Info_ValueForKey(info, "g_gametype"));
    if (gametype < 0 || gametype >= (int)ARRAY_LEN(names)) {
        return;
    }
    Com_sprintf(name, sizeof(name), "%s.cfg", names[gametype]);
    if (FS_ReadFile(name, NULL) <= 0) {
        return;
    }
    Cbuf_AddText(va("exec %s\n", name));
}

static qboolean CL_IsCvarLine(void) {
    static const char* const setters[] = {"set", "seta", "setu", "sets", "reset"};
    int i;

    for (i = 0; i < (int)ARRAY_LEN(setters); i++) {
        if (!Q_stricmp(Cmd_Argv(0), setters[i])) {
            return qtrue;
        }
    }
    return Cmd_Argc() > 1 && !Cmd_Exists(Cmd_Argv(0)) && Cvar_Flags(Cmd_Argv(0)) != CVAR_NONEXISTENT;
}

static void CL_ExecMapConfig(void) {
    union {
        char* c;
        void* v;
    } f;
    char map[MAX_QPATH], name[MAX_QPATH], line[MAX_STRING_CHARS];
    const char* p;
    int len, quotes;

    if (!cl_mapConfig->integer) {
        return;
    }
    Q_strncpyz(map, Info_ValueForKey(cl.gameState.stringData + cl.gameState.stringOffsets[CS_SERVERINFO], "mapname"), sizeof(map));
    if (!map[0] || strlen(map) > 40 || strpbrk(map, "/\\:\";") || strstr(map, "..")) {
        return;
    }
    Com_sprintf(name, sizeof(name), "mapConfig-%s.cfg", map);
    if (FS_ReadScriptFile(name, &f.v) <= 0) {
        Q_strncpyz(name, "mapConfig-default.cfg", sizeof(name));
        if (FS_ReadScriptFile(name, &f.v) <= 0) {
            return;
        }
    }
    Com_Printf("execing %s\n", name);
    for (p = f.c; *p; p += len + (p[len] != '\0')) {
        quotes = 0;
        for (len = 0; p[len] && p[len] != '\n' && p[len] != '\r' && (p[len] != ';' || (quotes & 1)); len++) {
            quotes += p[len] == '"';
        }
        if (len >= (int)sizeof(line)) {
            continue;
        }
        Com_Memcpy(line, p, len);
        line[len] = '\0';
        Cmd_TokenizeString(line);
        if (!Cmd_Argc()) {
            continue;
        }
        if (CL_IsCvarLine()) {
            Cmd_ExecuteString(line);
        } else {
            Cbuf_AddText(va("%s\n", line));
        }
    }
    FS_FreeFile(f.v);
}

void CL_ParseGamestate(msg_t* msg) {
    int i;
    entityState_t* es;
    int newnum;
    entityState_t nullstate;
    int cmd;
    char* s;
    char oldGame[MAX_QPATH];
    int demoPos;
    qboolean restarted;
    qboolean workshop;

    Con_Close();

    CL_DemoGamestate();

    clc.connectPacketCount = 0;

    CL_ClearState();

    clc.serverCommandSequence = MSG_ReadLong(msg);

    cl.gameState.dataCount = 1;
    while (1) {
        cmd = MSG_ReadByte(msg);

        if (cmd == svc_EOF) {
            break;
        }

        if (cmd == svc_configstring) {
            int len;

            i = MSG_ReadShort(msg);
            if (i < 0 || i >= MAX_CONFIGSTRINGS) {
                Com_Error(ERR_DROP, "configstring > MAX_CONFIGSTRINGS");
            }
            s = MSG_ReadBigString(msg);
            len = strlen(s);

            if (len + 1 + cl.gameState.dataCount > MAX_GAMESTATE_CHARS) {
                Com_Error(ERR_DROP, "MAX_GAMESTATE_CHARS exceeded");
            }

            cl.gameState.stringOffsets[i] = cl.gameState.dataCount;
            Com_Memcpy(cl.gameState.stringData + cl.gameState.dataCount, s, len + 1);
            cl.gameState.dataCount += len + 1;
        } else if (cmd == svc_baseline) {
            newnum = MSG_ReadBits(msg, GENTITYNUM_BITS);
            if (newnum < 0 || newnum >= MAX_GENTITIES) {
                Com_Error(ERR_DROP, "Baseline number out of range: %i", newnum);
            }
            Com_Memset(&nullstate, 0, sizeof(nullstate));
            es = &cl.entityBaselines[newnum];
            MSG_ReadDeltaEntity(msg, &nullstate, es, newnum);
        } else {
            Com_Error(ERR_DROP, "CL_ParseGamestate: bad command byte");
        }
    }

    clc.clientNum = MSG_ReadLong(msg);
    clc.checksumFeed = MSG_ReadLong(msg);

    Cvar_VariableStringBuffer("fs_game", oldGame, sizeof(oldGame));

    CL_ParseServerInfo();

    CL_SystemInfoChanged();

    if (cl_autoRecordDemo->integer && clc.demorecording)
        CL_StopRecord_f();

    if (!cl_oldGameSet && (Cvar_Flags("fs_game") & CVAR_MODIFIED)) {
        cl_oldGameSet = qtrue;
        Q_strncpyz(cl_oldGame, oldGame, sizeof(cl_oldGame));
    }

    CL_ReplayGamestate();

    workshop = CL_InitDownloads();

    demoPos = CL_DemoSuspend();
    restarted = FS_ConditionalRestart(clc.checksumFeed, qfalse);
    CL_DemoResume(demoPos);
    if (restarted) {
        char* music;
        char track[MAX_QPATH];
        char loopTrack[MAX_QPATH];

        S_StopBackgroundTrack();

        music = cl.gameState.stringData + cl.gameState.stringOffsets[CS_MUSIC];
        Q_strncpyz(track, COM_Parse(&music), sizeof(track));
        Q_strncpyz(loopTrack, COM_Parse(&music), sizeof(loopTrack));
        S_StartBackgroundTrack(track, loopTrack);
    }

    CL_WarmPlayersChanged();

    CL_ExecMapConfig();
    CL_ExecGametypeConfig();

    if (!workshop) {
        CL_DownloadsComplete();
    }

    Cvar_Set("cl_paused", "0");
}

void CL_ParseDownload(msg_t* msg) {
    int size;
    unsigned char data[MAX_MSGLEN];
    uint16_t block;

    if (!*clc.downloadTempName) {
        Com_Printf("Server sending download, but no download was requested\n");
        CL_AddReliableCommand("stopdl", qfalse);
        return;
    }

    block = MSG_ReadShort(msg);

    if (!block && !clc.downloadBlock) {
        clc.downloadSize = MSG_ReadLong(msg);

        Cvar_SetValue("cl_downloadSize", clc.downloadSize);

        if (clc.downloadSize < 0) {
            Com_Error(ERR_DROP, "%s", MSG_ReadString(msg));
            return;
        }
    }

    size = MSG_ReadShort(msg);
    if (size < 0 || size > sizeof(data)) {
        Com_Error(ERR_DROP, "CL_ParseDownload: Invalid size %d for download chunk", size);
        return;
    }

    MSG_ReadData(msg, data, size);

    if ((clc.downloadBlock & 0xFFFF) != block) {
        Com_DPrintf("CL_ParseDownload: Expected block %d, got %d\n", (clc.downloadBlock & 0xFFFF), block);
        return;
    }

    if (!clc.download) {
        clc.download = FS_SV_FOpenFileWrite(clc.downloadTempName);

        if (!clc.download) {
            Com_Printf("Could not create %s\n", clc.downloadTempName);
            CL_AddReliableCommand("stopdl", qfalse);
            CL_NextDownload();
            return;
        }
    }

    if (size)
        FS_Write(data, size, clc.download);

    CL_AddReliableCommand(va("nextdl %d", clc.downloadBlock), qfalse);
    clc.downloadBlock++;

    clc.downloadCount += size;

    Cvar_SetValue("cl_downloadCount", clc.downloadCount);

    if (!size) {
        if (clc.download) {
            FS_FCloseFile(clc.download);
            clc.download = 0;

            FS_SV_Rename(clc.downloadTempName, clc.downloadName, qfalse);
            FS_MarkDownloaded(clc.downloadName);
        }

        CL_WritePacket();
        CL_WritePacket();

        CL_NextDownload();
    }
}

static void CL_PeekServerId(const char* s) {
    const char* p;
    const char* end;
    int skip;

    if (clc.demoplaying) {
        return;
    }
    if (!strncmp(s, "cs ", 3)) {
        skip = 3;
    } else if (!strncmp(s, "bcs0 ", 5)) {
        skip = 5;
    } else {
        return;
    }
    if (atoi(s + skip) != CS_SYSTEMINFO || s[skip] < '0' || s[skip] > '9') {
        return;
    }
    p = strstr(s + skip, "\\sv_serverid\\");
    if (!p) {
        return;
    }
    p += 13;
    end = p;
    while (*end >= '0' && *end <= '9') {
        end++;
    }
    if (end == p || (*end != '\\' && *end != '"')) {
        return;
    }
    cl.serverId = atoi(p);
}

static char* CL_ReadCommandString(msg_t* msg, int* key) {
    static char string[MAX_STRING_CHARS];
    int l, c, hash;

    l = 0;
    hash = 0;
    while ((c = MSG_ReadByte(msg)) != -1 && c != 0 && l < (int)sizeof(string) - 1) {
        if (l < 32) {
            hash += (signed char)c * (119 + l);
        }
        string[l++] = c == '%' ? '.' : c;
    }
    string[l] = '\0';

    *key = hash ^ (hash >> 10) ^ (hash >> 20);
    return string;
}

void CL_ParseCommandString(msg_t* msg) {
    char* s;
    int seq;
    int index;
    int key;

    seq = MSG_ReadLong(msg);
    s = CL_ReadCommandString(msg, &key);

    if (clc.serverCommandSequence >= seq) {
        return;
    }
    clc.serverCommandSequence = seq;

    index = seq & (MAX_RELIABLE_COMMANDS - 1);
    clc.serverCommandKeys[index] = key;
    Q_strncpyz(clc.serverCommands[index], s, sizeof(clc.serverCommands[index]));
    CL_PeekServerId(clc.serverCommands[index]);
    CL_CgamePrefetchCommand(clc.serverCommands[index]);
    CL_ReplayCommand(seq, clc.serverCommands[index]);
}

void CL_ParseServerMessage(msg_t* msg) {
    int cmd;

    if (cl_shownet->integer == 1) {
        Com_Printf("%i ", msg->cursize);
    } else if (cl_shownet->integer >= 2) {
        Com_Printf("------------------\n");
    }

    MSG_Bitstream(msg);

    clc.reliableAcknowledge = MSG_ReadLong(msg);
    if (clc.reliableAcknowledge < clc.reliableSequence - MAX_RELIABLE_COMMANDS) {
        clc.reliableAcknowledge = clc.reliableSequence;
    }

    while (1) {
        if (msg->readcount > msg->cursize) {
            Com_Error(ERR_DROP, "CL_ParseServerMessage: read past end of server message");
            break;
        }

        cmd = MSG_ReadByte(msg);

        if (cmd == svc_EOF) {
            SHOWNET(msg, "END OF MESSAGE");
            break;
        }

        if (cl_shownet->integer >= 2) {
            if ((cmd < 0) || (!svc_strings[cmd])) {
                Com_Printf("%3i:BAD CMD %i\n", msg->readcount - 1, cmd);
            } else {
                SHOWNET(msg, svc_strings[cmd]);
            }
        }

        switch (cmd) {
            default:
                Com_Error(ERR_DROP, "CL_ParseServerMessage: Illegible server message %d\n", cmd);
                break;
            case svc_nop:
                break;
            case svc_serverCommand:
                CL_ParseCommandString(msg);
                break;
            case svc_gamestate:
                CL_ParseGamestate(msg);
                break;
            case svc_snapshot:
                CL_ParseSnapshot(msg);
                break;
            case svc_download:
                CL_ParseDownload(msg);
                break;
        }
    }
}
