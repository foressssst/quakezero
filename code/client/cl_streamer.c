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

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET stSocket_t;
#define STRM_INVALID INVALID_SOCKET
#define STRM_CLOSE closesocket
#define STRM_BLOCKED() (WSAGetLastError() == WSAEWOULDBLOCK)
#define STRM_SEND_FLAGS 0
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
typedef int stSocket_t;
#define STRM_INVALID (-1)
#define STRM_CLOSE close
#define STRM_BLOCKED() (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
#ifdef MSG_NOSIGNAL
#define STRM_SEND_FLAGS MSG_NOSIGNAL
#else
#define STRM_SEND_FLAGS 0
#endif
#endif

#include "client.h"

#define STRM_MAX_CONNS 32
#define STRM_REQ_MAX 4096
#define STRM_OUT_MAX (8 * 1024 * 1024)
#define STRM_STATE_MAX (512 * 1024)
#define STRM_READ_TIMEOUT 5000
#define STRM_PING_TIME 15000
#define STRM_RETRY_TIME 3000
#define STRM_FILE_CHUNK 65536
#define STRM_PAGES "streamer/"

enum { STRM_FREE, STRM_READING, STRM_EVENTS, STRM_CLOSING };

typedef struct {
    stSocket_t sock;
    int kind;
    char req[STRM_REQ_MAX];
    int reqLen;
    char* out;
    int outLen;
    int outCap;
    int opened;
    FILE* file;
    int fileLeft;
} stConn_t;

typedef struct {
    const char* path;
    const char* file;
    const char* type;
} stPage_t;

static const stPage_t stPages[] = {
    {"/score", "overlay.html", "text/html; charset=utf-8"},
    {"/frags", "overlay.html", "text/html; charset=utf-8"},
    {"/players", "overlay.html", "text/html; charset=utf-8"},
    {"/session", "overlay.html", "text/html; charset=utf-8"},
    {"/replay", "overlay.html", "text/html; charset=utf-8"},
    {"/streamer.css", "streamer.css", "text/css; charset=utf-8"},
    {"/streamer.js", "streamer.js", "text/javascript; charset=utf-8"},
    {"/panel.js", "panel.js", "text/javascript; charset=utf-8"},
    {"/worker.js", "worker.js", "text/javascript; charset=utf-8"},
};

static const char* const stGameDirs[] = {"fonts/", "icons/", "levelshots/", "ui/assets/flags/"};

static cvar_t* cl_streamerMode;
static cvar_t* cl_streamerPort;
static cvar_t* cl_streamerRate;
static cvar_t* cl_streamerClients;

static stSocket_t stListen = STRM_INVALID;
static int stListenPort;
static stConn_t stConns[STRM_MAX_CONNS];
static char stState[STRM_STATE_MAX];
static int stStateLen;
static int stNextPush;
static int stLastWrite;
static int stFailedPort;
static int stNextTry;
static int stEventCount;
#ifdef _WIN32
static qboolean stWsa;
#endif

static const char stOffline[] = "{\"version\":1,\"connected\":false}";

static void CL_StreamerNonBlocking(stSocket_t s) {
#ifdef _WIN32
    u_long one = 1;
    ioctlsocket(s, FIONBIO, &one);
#else
    int flags = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, flags | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
    {
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, (const void*)&one, sizeof(one));
    }
#endif
#endif
}

static void CL_StreamerDrop(stConn_t* c) {
    if (c->sock != STRM_INVALID) {
        STRM_CLOSE(c->sock);
    }
    if (c->file) {
        fclose(c->file);
    }
    free(c->out);
    Com_Memset(c, 0, sizeof(*c));
    c->sock = STRM_INVALID;
    c->kind = STRM_FREE;
}

static void CL_StreamerCount(void) {
    int i, n = 0;

    for (i = 0; i < STRM_MAX_CONNS; i++) {
        if (stConns[i].kind == STRM_EVENTS) {
            n++;
        }
    }
    if (stListen == STRM_INVALID && stFailedPort) {
        n = -1;
    }
    if (n != stEventCount) {
        stEventCount = n;
        Cvar_Set("cl_streamerClients", va("%i", n));
    }
}

static void CL_StreamerQueue(stConn_t* c, const char* data, int len) {
    char* grown;
    int cap;

    if (c->kind == STRM_FREE || len <= 0) {
        return;
    }
    if (c->outLen + len > STRM_OUT_MAX) {
        CL_StreamerDrop(c);
        return;
    }
    if (c->outLen + len > c->outCap) {
        cap = c->outCap ? c->outCap : 16384;
        while (cap < c->outLen + len) {
            cap *= 2;
        }
        grown = (char*)realloc(c->out, cap);
        if (!grown) {
            CL_StreamerDrop(c);
            return;
        }
        c->out = grown;
        c->outCap = cap;
    }
    Com_Memcpy(c->out + c->outLen, data, len);
    c->outLen += len;
}

static void CL_StreamerQueueText(stConn_t* c, const char* text) {
    CL_StreamerQueue(c, text, (int)strlen(text));
}

static void CL_StreamerCloseAll(void) {
    int i;

    for (i = 0; i < STRM_MAX_CONNS; i++) {
        if (stConns[i].kind != STRM_FREE) {
            CL_StreamerDrop(&stConns[i]);
        }
    }
    if (stListen != STRM_INVALID) {
        STRM_CLOSE(stListen);
        stListen = STRM_INVALID;
    }
    stListenPort = 0;
    CL_StreamerCount();
}

static qboolean CL_StreamerOpen(int port) {
    struct sockaddr_in addr;
    stSocket_t s;

#ifdef _WIN32
    if (!stWsa) {
        WSADATA data;
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            return qfalse;
        }
        stWsa = qtrue;
    }
#endif

    s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == STRM_INVALID) {
        return qfalse;
    }
#ifndef _WIN32
    {
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const void*)&one, sizeof(one));
    }
#endif
    Com_Memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(s, (struct sockaddr*)&addr, sizeof(addr)) != 0 || listen(s, 32) != 0) {
        STRM_CLOSE(s);
        return qfalse;
    }
    CL_StreamerNonBlocking(s);
    stListen = s;
    stListenPort = port;
    return qtrue;
}

static qboolean CL_StreamerGameReady(void) {
    return cgvm && cls.cgameStarted && clc.state == CA_ACTIVE;
}

static void CL_StreamerBuildState(void) {
    stStateLen = 0;
    if (CL_StreamerGameReady()) {
        VM_Call(cgvm, CG_STREAMER_STATE);
    }
    if (!stStateLen) {
        Q_strncpyz(stState, stOffline, sizeof(stState));
        stStateLen = (int)strlen(stState);
    }
}

static void CL_StreamerQueueEvent(stConn_t* c, const char* type, const char* json, int len) {
    CL_StreamerQueueText(c, "event: ");
    CL_StreamerQueueText(c, type);
    CL_StreamerQueueText(c, "\ndata: ");
    CL_StreamerQueue(c, json, len);
    CL_StreamerQueueText(c, "\n\n");
}

static void CL_StreamerBroadcast(const char* type, const char* json, int len) {
    int i;

    for (i = 0; i < STRM_MAX_CONNS; i++) {
        if (stConns[i].kind == STRM_EVENTS) {
            CL_StreamerQueueEvent(&stConns[i], type, json, len);
        }
    }
    stLastWrite = Sys_Milliseconds();
}

static void CL_StreamerHeader(const char* req, const char* name, char* out, int size) {
    const char* line = strchr(req, '\n');
    int len = (int)strlen(name);
    int i;

    out[0] = '\0';
    while (line && line[1] && line[1] != '\r' && line[1] != '\n') {
        line++;
        if (!Q_stricmpn(line, name, len) && line[len] == ':') {
            line += len + 1;
            while (*line == ' ' || *line == '\t') {
                line++;
            }
            for (i = 0; line[i] && line[i] != '\r' && line[i] != '\n' && i < size - 1; i++) {
                out[i] = line[i];
            }
            while (i > 0 && (out[i - 1] == ' ' || out[i - 1] == '\t')) {
                i--;
            }
            out[i] = '\0';
            return;
        }
        line = strchr(line, '\n');
    }
}

static qboolean CL_StreamerLocalName(const char* host) {
    const char* colon = strchr(host, ':');
    int len = colon ? (int)(colon - host) : (int)strlen(host);

    if (len != 9) {
        return qfalse;
    }
    return (!Q_stricmpn(host, "127.0.0.1", 9) || !Q_stricmpn(host, "localhost", 9)) ? qtrue : qfalse;
}

static qboolean CL_StreamerOriginAllowed(const char* origin) {
    if (!Q_stricmp(origin, "http://absolute")) {
        return qtrue;
    }
    if (!Q_stricmpn(origin, "http://", 7)) {
        return CL_StreamerLocalName(origin + 7);
    }
    if (!Q_stricmpn(origin, "https://", 8)) {
        return CL_StreamerLocalName(origin + 8);
    }
    return qfalse;
}

static void CL_StreamerCors(const char* origin, char* out, int size) {
    out[0] = '\0';
    if (origin[0]) {
        Com_sprintf(out, size,
                    "Access-Control-Allow-Origin: %s\r\n"
                    "Access-Control-Allow-Methods: GET, OPTIONS\r\n"
                    "Vary: Origin\r\n",
                    origin);
    }
}

static void CL_StreamerHead(stConn_t* c, const char* status, const char* type, int len, const char* cache,
                            const char* extra) {
    char head[1024];

    Com_sprintf(head, sizeof(head),
                "HTTP/1.1 %s\r\n"
                "Content-Type: %s\r\n"
                "Content-Length: %i\r\n"
                "X-Content-Type-Options: nosniff\r\n"
                "%s"
                "Cache-Control: %s\r\n"
                "Connection: close\r\n\r\n",
                status, type, len, extra, cache);
    CL_StreamerQueueText(c, head);
    if (c->kind != STRM_FREE) {
        c->kind = STRM_CLOSING;
    }
}

static void CL_StreamerRespond(stConn_t* c, const char* status, const char* type, const char* body, int len,
                               const char* origin) {
    char cors[384];

    CL_StreamerCors(origin, cors, sizeof(cors));
    CL_StreamerHead(c, status, type, len, "no-store", cors);
    CL_StreamerQueue(c, body, len);
}

static void CL_StreamerNotFound(stConn_t* c) {
    CL_StreamerRespond(c, "404 Not Found", "application/json", "{\"error\":\"not found\"}", 21, "");
}

static void CL_StreamerSendPage(stConn_t* c, const char* file, const char* type) {
    char path[MAX_QPATH];
    void* data;
    int len;

    Com_sprintf(path, sizeof(path), STRM_PAGES "%s", file);
    len = (int)FS_ReadOfficialFile(path, &data);
    if (len <= 0) {
        CL_StreamerNotFound(c);
        return;
    }
    CL_StreamerRespond(c, "200 OK", type, (const char*)data, len, "");
    FS_FreeFile(data);
}

static qboolean CL_StreamerPlainName(const char* name) {
    const char* p;

    if (!name[0] || strstr(name, "..") || strlen(name) >= MAX_QPATH) {
        return qfalse;
    }
    for (p = name; *p; p++) {
        if (!Q_isalpha(*p) && !(*p >= '0' && *p <= '9') && !strchr("_-./", *p)) {
            return qfalse;
        }
    }
    return qtrue;
}

static const char* CL_StreamerGameType(const char* name) {
    const char* ext = COM_GetExtension(name);

    if (!Q_stricmp(ext, "png")) {
        return "image/png";
    }
    if (!Q_stricmp(ext, "jpg")) {
        return "image/jpeg";
    }
    if (!Q_stricmp(ext, "ttf")) {
        return "font/ttf";
    }
    return NULL;
}

static void CL_StreamerSendGameFile(stConn_t* c, const char* name) {
    const char* type = CL_StreamerGameType(name);
    void* data = NULL;
    int len = -1;
    int i;

    for (i = 0; type && i < (int)ARRAY_LEN(stGameDirs); i++) {
        if (!Q_stricmpn(name, stGameDirs[i], strlen(stGameDirs[i])) && CL_StreamerPlainName(name)) {
            len = (int)FS_ReadFile(name, &data);
            break;
        }
    }
    if (len > 0) {
        CL_StreamerHead(c, "200 OK", type, len, "max-age=3600", "");
        CL_StreamerQueue(c, (const char*)data, len);
    } else {
        CL_StreamerNotFound(c);
    }
    if (data) {
        FS_FreeFile(data);
    }
}

static void CL_StreamerSendReplay(stConn_t* c, const char* name) {
    char range[64];
    char extra[128];
    const char* path;
    int size, from = 0, to = 0;
    FILE* f;

    if (!CL_StreamerPlainName(name) || strchr(name, '/') || Q_stricmp(COM_GetExtension(name), "mp4")) {
        CL_StreamerNotFound(c);
        return;
    }
    path = FS_BuildOSPath(Cvar_VariableString("fs_homepath"), FS_GetCurrentGameDir(), va("videos/replays/%s", name));
    f = Sys_FOpen(path, "rb");
    if (!f) {
        CL_StreamerNotFound(c);
        return;
    }
    fseek(f, 0, SEEK_END);
    size = (int)ftell(f);
    CL_StreamerHeader(c->req, "Range", range, sizeof(range));
    if (sscanf(range, "bytes=%d-%d", &from, &to) < 2) {
        to = size - 1;
    }
    if (size <= 0 || from < 0 || from >= size || to < from) {
        fclose(f);
        CL_StreamerHead(c, "416 Range Not Satisfiable", "video/mp4", 0, "no-store", "");
        return;
    }
    if (to >= size) {
        to = size - 1;
    }
    Com_sprintf(extra, sizeof(extra), "Accept-Ranges: bytes\r\n%s",
                range[0] ? va("Content-Range: bytes %i-%i/%i\r\n", from, to, size) : "");
    CL_StreamerHead(c, range[0] ? "206 Partial Content" : "200 OK", "video/mp4", to - from + 1, "no-store", extra);
    if (c->kind == STRM_FREE || fseek(f, from, SEEK_SET)) {
        fclose(f);
        return;
    }
    c->file = f;
    c->fileLeft = to - from + 1;
}

static void CL_StreamerRoute(stConn_t* c) {
    char method[16];
    char path[256];
    char host[128];
    char origin[192];
    char accept[256];
    char cors[384];
    char head[640];
    char* p;
    int i;

    c->req[c->reqLen] = '\0';
    p = c->req;
    for (i = 0; *p && *p != ' ' && i < (int)sizeof(method) - 1; i++) {
        method[i] = *p++;
    }
    method[i] = '\0';
    while (*p == ' ') {
        p++;
    }
    for (i = 0; *p && *p != ' ' && *p != '?' && *p != '#' && i < (int)sizeof(path) - 1; i++) {
        path[i] = *p++;
    }
    path[i] = '\0';
    if (i > 1 && path[i - 1] == '/') {
        path[i - 1] = '\0';
    }

    CL_StreamerHeader(c->req, "Host", host, sizeof(host));
    CL_StreamerHeader(c->req, "Origin", origin, sizeof(origin));
    if ((host[0] && !CL_StreamerLocalName(host)) || (origin[0] && !CL_StreamerOriginAllowed(origin))) {
        CL_StreamerRespond(c, "403 Forbidden", "application/json", "{\"error\":\"forbidden\"}", 21, "");
        return;
    }

    if (!Q_stricmp(method, "OPTIONS")) {
        CL_StreamerRespond(c, "204 No Content", "text/plain", "", 0, origin);
        return;
    }
    if (Q_stricmp(method, "GET")) {
        CL_StreamerRespond(c, "405 Method Not Allowed", "application/json", "{\"error\":\"method\"}", 18, origin);
        return;
    }
    CL_StreamerHeader(c->req, "Accept", accept, sizeof(accept));
    if (!strcmp(path, "/") && strstr(accept, "text/html")) {
        CL_StreamerSendPage(c, "panel.html", "text/html; charset=utf-8");
        return;
    }
    for (i = 0; i < (int)ARRAY_LEN(stPages); i++) {
        if (!Q_stricmp(path, stPages[i].path)) {
            CL_StreamerSendPage(c, stPages[i].file, stPages[i].type);
            return;
        }
    }
    if (!Q_stricmpn(path, "/game/", 6)) {
        CL_StreamerSendGameFile(c, path + 6);
        return;
    }
    if (!Q_stricmpn(path, "/replays/", 9)) {
        CL_StreamerSendReplay(c, path + 9);
        return;
    }
    if (!strcmp(path, "/") || !Q_stricmp(path, "/state")) {
        CL_StreamerBuildState();
        CL_StreamerRespond(c, "200 OK", "application/json; charset=utf-8", stState, stStateLen, origin);
        return;
    }
    if (!Q_stricmp(path, "/events")) {
        CL_StreamerCors(origin, cors, sizeof(cors));
        Com_sprintf(head, sizeof(head),
                    "HTTP/1.1 200 OK\r\n"
                    "Content-Type: text/event-stream; charset=utf-8\r\n"
                    "%s"
                    "Cache-Control: no-store\r\n"
                    "Connection: keep-alive\r\n\r\n"
                    "retry: 2000\n\n",
                    cors);
        CL_StreamerQueueText(c, head);
        if (c->kind == STRM_FREE) {
            return;
        }
        c->kind = STRM_EVENTS;
        CL_StreamerBuildState();
        CL_StreamerQueueEvent(c, "state", stState, stStateLen);
        CL_StreamerCount();
        return;
    }
    CL_StreamerRespond(c, "404 Not Found", "application/json", "{\"error\":\"not found\"}", 21, origin);
}

static void CL_StreamerAccept(void) {
    stSocket_t s;
    int i;

    for (;;) {
        for (i = 0; i < STRM_MAX_CONNS; i++) {
            if (stConns[i].kind == STRM_FREE) {
                break;
            }
        }
        if (i == STRM_MAX_CONNS) {
            return;
        }
        s = accept(stListen, NULL, NULL);
        if (s == STRM_INVALID) {
            return;
        }
        CL_StreamerNonBlocking(s);
        Com_Memset(&stConns[i], 0, sizeof(stConns[i]));
        stConns[i].sock = s;
        stConns[i].kind = STRM_READING;
        stConns[i].opened = Sys_Milliseconds();
    }
}

static void CL_StreamerRead(stConn_t* c) {
    char junk[1024];
    int n;

    if (c->kind != STRM_READING) {
        n = recv(c->sock, junk, sizeof(junk), 0);
        if (n == 0 || (n < 0 && !STRM_BLOCKED())) {
            CL_StreamerDrop(c);
        }
        return;
    }
    n = recv(c->sock, c->req + c->reqLen, STRM_REQ_MAX - 1 - c->reqLen, 0);
    if (n == 0 || (n < 0 && !STRM_BLOCKED())) {
        CL_StreamerDrop(c);
        return;
    }
    if (n > 0) {
        c->reqLen += n;
        c->req[c->reqLen] = '\0';
        if (strstr(c->req, "\r\n\r\n") || strstr(c->req, "\n\n")) {
            CL_StreamerRoute(c);
            return;
        }
        if (c->reqLen >= STRM_REQ_MAX - 1) {
            CL_StreamerRespond(c, "400 Bad Request", "application/json", "{\"error\":\"request\"}", 19, "");
            return;
        }
    }
    if (Sys_Milliseconds() - c->opened > STRM_READ_TIMEOUT) {
        CL_StreamerDrop(c);
    }
}

static void CL_StreamerReadFile(stConn_t* c) {
    char chunk[STRM_FILE_CHUNK];
    int n = c->fileLeft < STRM_FILE_CHUNK ? c->fileLeft : STRM_FILE_CHUNK;

    n = (int)fread(chunk, 1, n, c->file);
    c->fileLeft -= n;
    if (n <= 0 || c->fileLeft <= 0) {
        fclose(c->file);
        c->file = NULL;
    }
    CL_StreamerQueue(c, chunk, n);
}

static void CL_StreamerWrite(stConn_t* c) {
    int n;

    if (c->file && c->outLen < STRM_FILE_CHUNK) {
        CL_StreamerReadFile(c);
    }
    if (c->outLen > 0) {
        n = send(c->sock, c->out, c->outLen, STRM_SEND_FLAGS);
        if (n < 0) {
            if (!STRM_BLOCKED()) {
                CL_StreamerDrop(c);
            }
            return;
        }
        if (n > 0) {
            memmove(c->out, c->out + n, c->outLen - n);
            c->outLen -= n;
        }
    }
    if (c->kind == STRM_CLOSING && c->outLen == 0 && !c->file) {
        CL_StreamerDrop(c);
    }
}

void CL_StreamerPublish(const char* type, const char* json) {
    int len;

    if (!type || !json || stListen == STRM_INVALID) {
        return;
    }
    len = (int)strlen(json);
    if (!Q_stricmp(type, "state")) {
        if (len >= STRM_STATE_MAX) {
            return;
        }
        Com_Memcpy(stState, json, len + 1);
        stStateLen = len;
        return;
    }
    if (strpbrk(type, "\r\n") || strpbrk(json, "\r\n")) {
        return;
    }
    CL_StreamerBroadcast(type, json, len);
}

void CL_StreamerFrame(void) {
    int i, now, rate, port;

    if (com_demoWindowParent || !cl_streamerMode) {
        return;
    }
    port = cl_streamerPort->integer;
    if (!cl_streamerMode->integer || port < 1 || port > 65535) {
        stFailedPort = 0;
        if (stListen != STRM_INVALID || stEventCount) {
            CL_StreamerCloseAll();
        }
        return;
    }
    if (stListen != STRM_INVALID && stListenPort != port) {
        CL_StreamerCloseAll();
    }
    if (stListen == STRM_INVALID) {
        if (stFailedPort == port && Sys_Milliseconds() < stNextTry) {
            return;
        }
        if (!CL_StreamerOpen(port)) {
            stNextTry = Sys_Milliseconds() + STRM_RETRY_TIME;
            if (stFailedPort == port) {
                return;
            }
            stFailedPort = port;
            CL_StreamerCount();
            Com_Printf(S_COLOR_YELLOW "Streamer Mode: could not open port %i. It may already be in use. Change it with cl_streamerPort.\n", port);
            return;
        }
        stFailedPort = 0;
        stNextPush = 0;
        Com_Printf("Streamer Mode: open http://127.0.0.1:%i in your browser to add the overlays to OBS\n", port);
    }

    CL_StreamerAccept();
    for (i = 0; i < STRM_MAX_CONNS; i++) {
        if (stConns[i].kind != STRM_FREE) {
            CL_StreamerRead(&stConns[i]);
        }
    }
    CL_StreamerCount();

    now = Sys_Milliseconds();
    if (stEventCount > 0) {
        rate = cl_streamerRate->integer;
        if (rate < 1) {
            rate = 1;
        } else if (rate > 60) {
            rate = 60;
        }
        if (now >= stNextPush) {
            stNextPush = now + 1000 / rate;
            CL_StreamerBuildState();
            CL_StreamerBroadcast("state", stState, stStateLen);
        } else if (now - stLastWrite > STRM_PING_TIME) {
            for (i = 0; i < STRM_MAX_CONNS; i++) {
                if (stConns[i].kind == STRM_EVENTS) {
                    CL_StreamerQueueText(&stConns[i], ": ping\n\n");
                }
            }
            stLastWrite = now;
        }
    }

    for (i = 0; i < STRM_MAX_CONNS; i++) {
        if (stConns[i].kind != STRM_FREE) {
            CL_StreamerWrite(&stConns[i]);
        }
    }
    CL_StreamerCount();
}

void CL_StreamerInit(void) {
    int i;

    for (i = 0; i < STRM_MAX_CONNS; i++) {
        stConns[i].sock = STRM_INVALID;
        stConns[i].kind = STRM_FREE;
    }
    cl_streamerMode = Cvar_Get("cl_streamerMode", "0", CVAR_ARCHIVE | CVAR_USERSAVE);
    cl_streamerPort = Cvar_Get("cl_streamerPort", "27970", CVAR_ARCHIVE | CVAR_USERSAVE);
    Cvar_CheckRange(cl_streamerPort, 1, 65535, qtrue);
    cl_streamerRate = Cvar_Get("cl_streamerRate", "10", CVAR_ARCHIVE | CVAR_USERSAVE);
    Cvar_CheckRange(cl_streamerRate, 1, 60, qtrue);
    cl_streamerClients = Cvar_Get("cl_streamerClients", "0", CVAR_ROM);
    Cvar_Get("cl_streamerSession", "", CVAR_ROM);
}

void CL_StreamerShutdown(void) {
    CL_StreamerCloseAll();
}
