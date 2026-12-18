#include "client.h"
#include "../qcommon/json.h"
#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_thread.h>
#include <SDL3/SDL_timer.h>

#define MM_MAX_SERVERS MAX_GLOBAL_SERVERS
#define MM_POLL_MS 3000
#define MM_PING_LIMIT 50
#define MM_DISCOVERY_MS 12000
#define MM_CANCEL_RETRY_MS 500
#define MM_CANCEL_TRIES 3
#define MM_QUIT_WAIT_MS 2000
#define MM_REQUEST_LIMIT (128 + MM_MAX_SERVERS * 68)

typedef enum {
    MM_IDLE,
    MM_DISCOVER,
    MM_JOIN,
    MM_POLL,
    MM_CANCEL
} mmPhase_t;

enum {
    MM_HTTP_IDLE,
    MM_HTTP_PENDING,
    MM_HTTP_DONE
};

static mmPhase_t mmPhase;
static cvar_t* mmUrl;
static SDL_AtomicInt mmHttp, mmCancelHttp, mmUseSlash;
static int mmNext, mmFailures, mmNumServers, mmHttpStatus;
static int mmCancelAttempts;
static unsigned int mmStarted, mmElapsedSeconds, mmCancelStarted;
static uint64_t mmSteamId;
static char mmEndpoint[MAX_CVAR_VALUE_STRING];
static char mmJoin[MM_REQUEST_LIMIT], mmCommand[96], mmResponse[512];
static char mmToken[33];
static char mmServers[MM_MAX_SERVERS][22];
static qboolean mmCancelAcknowledged;

static int CL_MatchmakingPost(const char* body, char* response, int size) {
    char endpoint[sizeof(mmEndpoint)];

    if (!SDL_GetAtomicInt(&mmUseSlash)) {
        int status = CL_HttpPostJson(mmEndpoint, body, response, size);
        size_t length = strlen(mmEndpoint);

        if ((status != 301 && status != 308) || !strchr(mmEndpoint + 8, '/') || strpbrk(mmEndpoint + 8, "?#") ||
            mmEndpoint[length - 1] == '/' || length + 1 >= sizeof(mmEndpoint)) {
            return status;
        }
        // Retry the same HTTPS URL with a slash. A server redirect can point to HTTP or another host.
        SDL_SetAtomicInt(&mmUseSlash, 1);
    }
    Com_sprintf(endpoint, sizeof(endpoint), "%s/", mmEndpoint);
    return CL_HttpPostJson(endpoint, body, response, size);
}

static int SDLCALL CL_MatchmakingThread(void* body) {
    mmHttpStatus = CL_MatchmakingPost(body, mmResponse, sizeof(mmResponse));
    SDL_SetAtomicInt(&mmHttp, MM_HTTP_DONE);
    return 0;
}

static int SDLCALL CL_MatchmakingCancelThread(void* unused) {
    char body[128], response[256], status[32] = "";

    Com_sprintf(body, sizeof(body), "{\"action\":\"cancel\",\"token\":\"%s\",\"steamid\":\"%llu\"}",
                mmToken, (unsigned long long)mmSteamId);
    if (CL_MatchmakingPost(body, response, sizeof(response)) == 200 && response[0] == '{') {
        const char* end = response + strlen(response);

        JSON_ValueGetString(JSON_ObjectGetNamedValue(response, end, "status"), end, status, sizeof(status));
    }
    mmCancelAcknowledged = (qboolean)(strcmp(status, "cancelled") == 0);
    SDL_SetAtomicInt(&mmCancelHttp, MM_HTTP_DONE);
    return 0;
}

static void CL_MatchmakingStatus(const char* status) {
    Cvar_Set("cl_matchmakingStatus", status);
    Cvar_Set("cl_matchmakingActive", mmPhase != MM_IDLE && mmPhase != MM_CANCEL ? "1" : "0");
}

static void CL_MatchmakingFinish(const char* status) {
    Steam_ReleaseDuelServers();
    mmPhase = MM_IDLE;
    Cvar_Set("cl_matchmakingElapsed", "");
    CL_MatchmakingStatus(status);
}

static void CL_MatchmakingCancelFrame(int now) {
    SDL_Thread* thread;
    int result = SDL_GetAtomicInt(&mmCancelHttp);

    if (result == MM_HTTP_PENDING) {
        return;
    }
    if (result == MM_HTTP_DONE && (mmCancelAcknowledged || mmCancelAttempts >= MM_CANCEL_TRIES)) {
        if (SDL_GetAtomicInt(&mmHttp) != MM_HTTP_PENDING) {
            SDL_SetAtomicInt(&mmHttp, MM_HTTP_IDLE);
            SDL_SetAtomicInt(&mmCancelHttp, MM_HTTP_IDLE);
            CL_MatchmakingFinish(mmCancelAcknowledged ? "" : "Search cancellation could not be confirmed.");
        }
        return;
    }
    if (mmCancelAttempts && (unsigned int)now - mmCancelStarted < MM_CANCEL_RETRY_MS) {
        return;
    }

    mmCancelAttempts++;
    mmCancelStarted = (unsigned int)now;
    SDL_SetAtomicInt(&mmCancelHttp, MM_HTTP_PENDING);
    thread = SDL_CreateThread(CL_MatchmakingCancelThread, "matchmaking cancel", NULL);
    if (thread) {
        SDL_DetachThread(thread);
    } else {
        mmCancelAcknowledged = qfalse;
        SDL_SetAtomicInt(&mmCancelHttp, MM_HTTP_DONE);
    }
}

void CL_MatchmakingCancel(void) {
    if (mmPhase == MM_IDLE || mmPhase == MM_CANCEL) {
        return;
    }
    if (mmPhase == MM_DISCOVER) {
        CL_MatchmakingFinish("");
        return;
    }

    mmPhase = MM_CANCEL;
    mmCancelAttempts = 0;
    CL_MatchmakingStatus("Cancelling search...");
    CL_MatchmakingCancelFrame(Sys_Milliseconds());
}

void CL_MatchmakingShutdown(qboolean quit) {
    unsigned int start = (unsigned int)Sys_Milliseconds();

    CL_MatchmakingCancel();
    while (quit && mmPhase == MM_CANCEL && (unsigned int)Sys_Milliseconds() - start < MM_QUIT_WAIT_MS) {
        if (SDL_GetAtomicInt(&mmCancelHttp) == MM_HTTP_DONE && mmCancelAcknowledged) {
            break;
        }
        CL_MatchmakingCancelFrame(Sys_Milliseconds());
        SDL_Delay(10);
    }
}

static void CL_MatchmakingToggle_f(void) {
    byte random[16];
    int i, now;

    if (mmPhase != MM_IDLE) {
        CL_MatchmakingCancel();
        return;
    }

    if (clc.state != CA_DISCONNECTED || clc.demoplaying) {
        CL_MatchmakingFinish("Return to the main menu to search.");
        return;
    }
    mmSteamId = Steam_ClientSteamID();
    if (!mmSteamId) {
        CL_MatchmakingFinish("Sign in to Steam to search.");
        return;
    }
    if (Q_strncmp(mmUrl->string, "https://", 8) || !mmUrl->string[8]) {
        CL_MatchmakingFinish("Set cl_matchmakingUrl to search.");
        return;
    }
    if (!Sys_RandomBytes(random, sizeof(random)) || !Steam_RequestDuelServers()) {
        CL_MatchmakingFinish("Could not start the server search.");
        return;
    }

    for (i = 0; i < (int)sizeof(random); i++) {
        Com_sprintf(mmToken + i * 2, 3, "%02x", (unsigned int)random[i]);
    }
    Q_strncpyz(mmEndpoint, mmUrl->string, sizeof(mmEndpoint));
    SDL_SetAtomicInt(&mmUseSlash, 0);
    mmNumServers = 0;
    mmFailures = 0;
    now = Sys_Milliseconds();
    mmStarted = (unsigned int)now;
    mmElapsedSeconds = 0;
    mmNext = now + MM_DISCOVERY_MS;
    mmPhase = MM_DISCOVER;
    Cvar_Set("cl_matchmakingElapsed", "00:00");
    CL_MatchmakingStatus("Pinging duel servers");
}

static void CL_MatchmakingBuildJoin(void) {
    int count = Steam_DuelServerCount();
    int i, used;

    used = Com_sprintf(mmJoin, sizeof(mmJoin), "{\"action\":\"join\",\"token\":\"%s\",\"steamid\":\"%llu\",\"servers\":[",
                       mmToken, (unsigned long long)mmSteamId);

    for (i = 0; i < count && mmNumServers < MM_MAX_SERVERS; i++) {
        char info[MAX_INFO_STRING];
        char* address = mmServers[mmNumServers];
        unsigned int ip;
        unsigned short port;
        int ping;

        if (!Steam_DuelServerGet(i, &ip, &port, &ping, info, sizeof(info)) || !ip || !port ||
            ping <= 0 || ping > MM_PING_LIMIT || atoi(Info_ValueForKey(info, "gametype")) != GT_DUEL ||
            atoi(Info_ValueForKey(info, "g_needpass")) || atoi(Info_ValueForKey(info, "clients")) != 0 ||
            atoi(Info_ValueForKey(info, "sv_maxclients")) < 2) {
            continue;
        }
        Com_sprintf(address, sizeof(mmServers[0]), "%u.%u.%u.%u:%u",
                    ip >> 24, (ip >> 16) & 255, (ip >> 8) & 255, ip & 255, (unsigned int)port);
        used += Com_sprintf(mmJoin + used, (int)sizeof(mmJoin) - used,
                            "%s{\"address\":\"%s\",\"ping\":%d,\"empty\":true}", mmNumServers ? "," : "", address, ping);
        mmNumServers++;
    }
    Q_strncpyz(mmJoin + used, "]}", (int)sizeof(mmJoin) - used);
}

static void CL_MatchmakingReply(int now) {
    char status[32] = "", address[sizeof(mmServers[0])] = "";
    const char* end;
    int i;

    if (mmResponse[0] == '{') {
        end = mmResponse + strlen(mmResponse);
        JSON_ValueGetString(JSON_ObjectGetNamedValue(mmResponse, end, "status"), end, status, sizeof(status));
        JSON_ValueGetString(JSON_ObjectGetNamedValue(mmResponse, end, "address"), end, address, sizeof(address));
    }

    if (mmHttpStatus == 200 && !strcmp(status, "queued")) {
        mmFailures = 0;
        mmPhase = MM_POLL;
        mmNext = now + MM_POLL_MS;
        CL_MatchmakingStatus("Searching for a duel");
        return;
    }
    if (mmHttpStatus == 200 && !strcmp(status, "matched")) {
        for (i = 0; i < mmNumServers; i++) {
            if (!strcmp(address, mmServers[i])) {
                CL_MatchmakingFinish("");
                Cbuf_AddText(va("connect %s\n", mmServers[i]));
                return;
            }
        }
        CL_MatchmakingFinish("Matchmaking returned an unexpected server.");
    } else if (!strcmp(status, "unrated")) {
        CL_MatchmakingFinish("No duel rating found on QLStats.");
    } else if (!strcmp(status, "no_servers")) {
        CL_MatchmakingFinish("No empty duel servers within 50 ms.");
    } else if (!strcmp(status, "duplicate")) {
        CL_MatchmakingFinish("A duel search is already active.");
    } else if (!strcmp(status, "expired")) {
        CL_MatchmakingFinish("Search expired. Try again.");
    } else if (mmHttpStatus >= 300 && mmHttpStatus < 500 && mmHttpStatus != 429) {
        CL_MatchmakingFinish(va("Check the matchmaking URL (HTTP %i).", mmHttpStatus));
    } else if (++mmFailures < 3) {
        mmNext = now + MM_POLL_MS;
        CL_MatchmakingStatus("Reconnecting");
    } else if (!strcmp(status, "database_unavailable")) {
        CL_MatchmakingFinish("Matchmaking database is unavailable.");
    } else if (!strcmp(status, "rating_unavailable")) {
        CL_MatchmakingFinish("Could not load your rating from QLStats.");
    } else if (mmHttpStatus) {
        CL_MatchmakingFinish(va("Matchmaking server error (HTTP %i).", mmHttpStatus));
    } else {
        CL_MatchmakingFinish("Could not reach the matchmaking server.");
    }
}

void CL_MatchmakingFrame(void) {
    SDL_Thread* thread;
    int now, result;
    unsigned int elapsed;

    if (mmPhase == MM_IDLE) {
        return;
    }
    now = Sys_Milliseconds();
    if (clc.state != CA_DISCONNECTED || clc.demoplaying) {
        CL_MatchmakingCancel();
    }
    if (mmPhase == MM_CANCEL) {
        CL_MatchmakingCancelFrame(now);
        return;
    }
    if (mmPhase == MM_IDLE) {
        return;
    }

    elapsed = ((unsigned int)now - mmStarted) / 1000;
    if (elapsed != mmElapsedSeconds) {
        mmElapsedSeconds = elapsed;
        Cvar_Set("cl_matchmakingElapsed", va("%02u:%02u", elapsed / 60, elapsed % 60));
    }

    if (mmPhase == MM_DISCOVER) {
        if (Steam_DuelServersRefreshing() && now < mmNext) {
            return;
        }
        CL_MatchmakingBuildJoin();
        Steam_ReleaseDuelServers();
        if (!mmNumServers) {
            CL_MatchmakingFinish("No empty duel servers within 50 ms.");
            return;
        }
        mmPhase = MM_JOIN;
        mmNext = 0;
        CL_MatchmakingStatus("Searching for a duel");
    }

    result = SDL_GetAtomicInt(&mmHttp);
    if (result == MM_HTTP_PENDING) {
        return;
    }
    if (result != MM_HTTP_IDLE) {
        SDL_SetAtomicInt(&mmHttp, MM_HTTP_IDLE);
        CL_MatchmakingReply(now);
        return;
    }
    if (now < mmNext) {
        return;
    }

    if (mmPhase != MM_JOIN) {
        Com_sprintf(mmCommand, sizeof(mmCommand), "{\"action\":\"poll\",\"token\":\"%s\"}", mmToken);
    }
    SDL_SetAtomicInt(&mmHttp, MM_HTTP_PENDING);
    thread = SDL_CreateThread(CL_MatchmakingThread, "matchmaking", mmPhase == MM_JOIN ? mmJoin : mmCommand);
    if (thread) {
        SDL_DetachThread(thread);
    } else {
        mmResponse[0] = '\0';
        mmHttpStatus = 0;
        SDL_SetAtomicInt(&mmHttp, MM_HTTP_DONE);
    }
}

void CL_MatchmakingInit(void) {
    mmUrl = Cvar_Get("cl_matchmakingUrl", "https://quakelive.ru/mm/index.php", CVAR_ARCHIVE);
    Cvar_Get("cl_matchmakingActive", "0", CVAR_ROM);
    Cvar_Get("cl_matchmakingStatus", "", CVAR_ROM);
    Cvar_Get("cl_matchmakingElapsed", "", CVAR_ROM);
    Cmd_AddCommand("matchmaking_toggle", CL_MatchmakingToggle_f);
}
