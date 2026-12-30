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
#define PSAPI_VERSION 1

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"
#include "sys_local.h"

#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#endif
#include <lmerr.h>
#include <lmcons.h>
#include <lmwksta.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <direct.h>
#include <io.h>
#include <conio.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <psapi.h>
#include <sys/stat.h>
#include <time.h>
#include <float.h>
#include <signal.h>
#include <stdlib.h>
#include <dbghelp.h>
#include <tlhelp32.h>

#ifndef KEY_WOW64_32KEY
#define KEY_WOW64_32KEY 0x0200
#endif

static char homePath[MAX_OSPATH] = {0};

static char steamPath[MAX_OSPATH] = {0};

static UINT timerResolution = 0;

#ifndef _RC_CHOP

#define _MCW_EM 0x0008001fU
#define _MCW_RC 0x00000300U
#define _MCW_PC 0x00030000U
#define _RC_NEAR 0x00000000U
#define _PC_53 0x00010000U

unsigned int _controlfp(unsigned int new, unsigned int mask);
#endif

#define FPUCWMASK1 (_MCW_RC | _MCW_EM)
#define FPUCW (_RC_NEAR | _MCW_EM | _PC_53)

#ifdef _WIN64
#define FPUCWMASK (FPUCWMASK1)
#else
#define FPUCWMASK (FPUCWMASK1 | _MCW_PC)
#endif

void Sys_SetFloatEnv(void) {
    _controlfp(FPUCW, FPUCWMASK);
}

#define HOMEPATH_UPSTREAM_NAME_WIN "quakelive"

static void Sys_MoveUpstreamHomePath(const char* appData) {
    char oldPath[MAX_OSPATH];
    char newPath[MAX_OSPATH];
    DWORD attributes;

    Com_sprintf(oldPath, sizeof(oldPath), "%s%c%s", appData, PATH_SEP, HOMEPATH_UPSTREAM_NAME_WIN);
    Com_sprintf(newPath, sizeof(newPath), "%s%c%s", appData, PATH_SEP, HOMEPATH_NAME_WIN);

    if (GetFileAttributesA(newPath) != INVALID_FILE_ATTRIBUTES) {
        return;
    }
    attributes = GetFileAttributesA(oldPath);
    if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return;
    }
    if (MoveFileA(oldPath, newPath)) {
        Com_Printf("Moved your data from %s to %s\n", oldPath, newPath);
    } else {
        Com_Printf("WARNING: couldn't move %s to %s (error %lu)\n", oldPath, newPath, GetLastError());
    }
}

static void Sys_MoveLegacyDir(const char* parent, const char* oldName, const char* newName) {
    char oldPath[MAX_OSPATH];
    char newPath[MAX_OSPATH];
    DWORD attributes;

    Com_sprintf(oldPath, sizeof(oldPath), "%s%c%s", parent, PATH_SEP, oldName);
    Com_sprintf(newPath, sizeof(newPath), "%s%c%s", parent, PATH_SEP, newName);
    if (GetFileAttributesA(newPath) != INVALID_FILE_ATTRIBUTES) {
        return;
    }
    attributes = GetFileAttributesA(oldPath);
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        MoveFileA(oldPath, newPath);
    }
}

char* Sys_DefaultHomePath(void) {
    TCHAR szPath[MAX_PATH];
    FARPROC qSHGetFolderPath;
    HMODULE shfolder = LoadLibrary("shfolder.dll");

    if (shfolder == NULL) {
        Com_Printf("Unable to load SHFolder.dll\n");
        return NULL;
    }

    if (!*homePath && com_homepath) {
        qSHGetFolderPath = GetProcAddress(shfolder, "SHGetFolderPathA");
        if (qSHGetFolderPath == NULL) {
            Com_Printf("Unable to find SHGetFolderPath in SHFolder.dll\n");
            FreeLibrary(shfolder);
            return NULL;
        }

        if (!SUCCEEDED(qSHGetFolderPath(NULL, CSIDL_APPDATA,
                                        NULL, 0, szPath))) {
            Com_Printf("Unable to detect CSIDL_APPDATA\n");
            FreeLibrary(shfolder);
            return NULL;
        }

        Com_sprintf(homePath, sizeof(homePath), "%s%c", szPath, PATH_SEP);

        if (com_homepath->string[0]) {
            Q_strcat(homePath, sizeof(homePath), com_homepath->string);
        } else {
            Sys_MoveUpstreamHomePath(szPath);
            Q_strcat(homePath, sizeof(homePath), HOMEPATH_NAME_WIN);
        }
    }

    FreeLibrary(shfolder);
    return homePath;
}

char* Sys_DefaultCachePath(void) {
    static char cachePath[MAX_OSPATH];
    TCHAR szPath[MAX_PATH];
    FARPROC qSHGetFolderPath;
    HMODULE shfolder;

    if (cachePath[0]) {
        return cachePath;
    }

    shfolder = LoadLibrary("shfolder.dll");
    if (shfolder == NULL) {
        return NULL;
    }
    qSHGetFolderPath = GetProcAddress(shfolder, "SHGetFolderPathA");
    if (qSHGetFolderPath && SUCCEEDED(qSHGetFolderPath(NULL, CSIDL_LOCAL_APPDATA, NULL, 0, szPath))) {
        if (!(com_homepath && com_homepath->string[0])) {
            Sys_MoveLegacyDir(szPath, HOMEPATH_NAME_LEGACY, HOMEPATH_NAME_WIN);
        }
        Com_sprintf(cachePath, sizeof(cachePath), "%s%c%s", szPath, PATH_SEP,
                    (com_homepath && com_homepath->string[0]) ? com_homepath->string : HOMEPATH_NAME_WIN);
    }
    FreeLibrary(shfolder);

    return cachePath[0] ? cachePath : NULL;
}

qboolean Sys_RemoveDir(const char* path) {
    return RemoveDirectoryA(path) ? qtrue : qfalse;
}

qboolean Sys_SteamRunning(void) {
    DWORD pid = 0, size = sizeof(pid), code = 0;
    HANDLE proc;
    qboolean alive;

    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam\\ActiveProcess", "pid", RRF_RT_REG_DWORD, NULL, &pid,
                     &size) != ERROR_SUCCESS ||
        !pid) {
        return qfalse;
    }
    proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!proc) {
        return qfalse;
    }
    alive = GetExitCodeProcess(proc, &code) && code == STILL_ACTIVE ? qtrue : qfalse;
    CloseHandle(proc);
    return alive;
}

qboolean Sys_SteamReady(void) {
    DWORD user = 0, size = sizeof(user);

    if (RegGetValueA(HKEY_CURRENT_USER, "Software\\Valve\\Steam\\ActiveProcess", "ActiveUser", RRF_RT_REG_DWORD, NULL,
                     &user, &size) != ERROR_SUCCESS) {
        return qfalse;
    }
    return user && Sys_SteamRunning() ? qtrue : qfalse;
}

qboolean Sys_StartSteam(void) {
    return (INT_PTR)ShellExecuteA(NULL, "open", "steam://open/main", NULL, NULL, SW_SHOWNORMAL) > 32 ? qtrue : qfalse;
}

#ifdef STEAMPATH_NAME
static qboolean Sys_QLHasWebPak(const char* qlDir) {
    char path[MAX_OSPATH];
    FILE* f;

    Com_sprintf(path, sizeof(path), "%s\\web.pak", qlDir);
    f = fopen(path, "rb");
    if (f) {
        fclose(f);
        return qtrue;
    }
    return qfalse;
}

static qboolean Sys_SteamQLFromLibraries(const char* steamRoot, char* out, int outSize) {
    static const char* const vdfs[] = { "steamapps\\libraryfolders.vdf", "config\\libraryfolders.vdf" };
    char vdfPath[MAX_OSPATH];
    char* buf;
    const char* p;
    FILE* f;
    long size;
    size_t got;
    int i;

    for (i = 0; i < (int)ARRAY_LEN(vdfs); i++) {
        Com_sprintf(vdfPath, sizeof(vdfPath), "%s\\%s", steamRoot, vdfs[i]);
        f = fopen(vdfPath, "rb");
        if (!f) {
            continue;
        }

        fseek(f, 0, SEEK_END);
        size = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (size <= 0 || size > 4 * 1024 * 1024) {
            fclose(f);
            continue;
        }

        buf = Z_Malloc(size + 1);
        got = fread(buf, 1, size, f);
        fclose(f);
        buf[got] = '\0';

        p = buf;
        while ((p = strstr(p, "\"path\"")) != NULL) {
            char lib[MAX_OSPATH];
            char cand[MAX_OSPATH];
            int n = 0;

            p += 6;
            while (*p && *p != '"') {
                p++;
            }
            if (*p != '"') {
                break;
            }
            p++;
            while (*p && *p != '"' && n < (int)sizeof(lib) - 1) {
                if (*p == '\\' && p[1] == '\\') {
                    lib[n++] = '\\';
                    p += 2;
                } else {
                    lib[n++] = *p++;
                }
            }
            lib[n] = '\0';
            if (*p == '"') {
                p++;
            }

            Com_sprintf(cand, sizeof(cand), "%s\\steamapps\\common\\%s", lib, STEAMPATH_NAME);
            if (Sys_QLHasWebPak(cand)) {
                Q_strncpyz(out, cand, outSize);
                Z_Free(buf);
                return qtrue;
            }
        }

        Z_Free(buf);
    }

    return qfalse;
}
#endif

char* Sys_SteamPath(void) {
#if defined(STEAMPATH_NAME) || defined(STEAMPATH_APPID)
    HKEY steamRegKey;
    DWORD pathLen = MAX_OSPATH;
    qboolean finishPath = qfalse;

#ifdef STEAMPATH_APPID
    if (!steamPath[0] && !RegOpenKeyEx(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Steam App " STEAMPATH_APPID, 0, KEY_QUERY_VALUE | KEY_WOW64_32KEY, &steamRegKey)) {
        pathLen = MAX_OSPATH;
        if (RegQueryValueEx(steamRegKey, "InstallLocation", NULL, NULL, (LPBYTE)steamPath, &pathLen))
            steamPath[0] = '\0';

        RegCloseKey(steamRegKey);
    }
#endif

#ifdef STEAMPATH_NAME
    if (!steamPath[0] && !RegOpenKeyEx(HKEY_CURRENT_USER, "Software\\Valve\\Steam", 0, KEY_QUERY_VALUE, &steamRegKey)) {
        pathLen = MAX_OSPATH;
        if (RegQueryValueEx(steamRegKey, "SteamPath", NULL, NULL, (LPBYTE)steamPath, &pathLen))
            if (RegQueryValueEx(steamRegKey, "InstallPath", NULL, NULL, (LPBYTE)steamPath, &pathLen))
                steamPath[0] = '\0';

        if (steamPath[0])
            finishPath = qtrue;

        RegCloseKey(steamRegKey);
    }
#endif

    if (steamPath[0]) {
        if (pathLen == MAX_OSPATH)
            pathLen--;

        steamPath[pathLen] = '\0';

        {
            char *s;
            for (s = steamPath; *s; s++) {
                if (*s == '/') *s = '\\';
            }
        }

        if (finishPath) {
#ifdef STEAMPATH_NAME
            char steamRoot[MAX_OSPATH];
            char found[MAX_OSPATH];

            Q_strncpyz(steamRoot, steamPath, sizeof(steamRoot));
            Q_strcat(steamPath, MAX_OSPATH, "\\SteamApps\\common\\" STEAMPATH_NAME);

            if (!Sys_QLHasWebPak(steamPath) && Sys_SteamQLFromLibraries(steamRoot, found, sizeof(found)))
                Q_strncpyz(steamPath, found, sizeof(steamPath));
#else
            Q_strcat(steamPath, MAX_OSPATH, "\\SteamApps\\common\\" STEAMPATH_NAME);
#endif
        }
    }
#endif

    return steamPath;
}

int sys_timeBase;
int Sys_Milliseconds(void) {
    int sys_curtime;
    static qboolean initialized = qfalse;

    if (!initialized) {
        sys_timeBase = timeGetTime();
        initialized = qtrue;
    }
    sys_curtime = timeGetTime() - sys_timeBase;

    return sys_curtime;
}

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

qboolean Sys_SleepMicroseconds(int64_t usec) {
    static HANDLE timer;
    static qboolean tried;
    LARGE_INTEGER due;

    if (!tried) {
        tried = qtrue;
        timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    }
    if (!timer || usec <= 0) {
        return qfalse;
    }
    due.QuadPart = -usec * 10;
    if (!SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE)) {
        return qfalse;
    }
    return WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0 ? qtrue : qfalse;
}

int64_t Sys_Microseconds(void) {
    static LARGE_INTEGER frequency;
    static LARGE_INTEGER base;
    LARGE_INTEGER now;

    if (!frequency.QuadPart) {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&base);
        if (!frequency.QuadPart) {
            return (int64_t)Sys_Milliseconds() * 1000;
        }
    }
    QueryPerformanceCounter(&now);
    return ((now.QuadPart - base.QuadPart) * 1000000LL) / frequency.QuadPart;
}

typedef struct {
    void (*function)(void*);
    void* argument;
} sysThreadStart_t;

static DWORD WINAPI Sys_ThreadEntry(LPVOID parameter) {
    sysThreadStart_t start = *(sysThreadStart_t*)parameter;

    free(parameter);
    start.function(start.argument);
    return 0;
}

qboolean Sys_WebFetch(const char* url, const char* ospath, int maxBytes) {
    wchar_t wideUrl[2048];
    wchar_t host[256];
    wchar_t path[1536];
    URL_COMPONENTS parts;
    HINTERNET session = NULL;
    HINTERNET connection = NULL;
    HINTERNET request = NULL;
    FILE* out = NULL;
    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    DWORD available, read;
    char buffer[16384];
    int total = 0;
    qboolean ok = qfalse;

    if (!url || !ospath) {
        return qfalse;
    }

    if (MultiByteToWideChar(CP_UTF8, 0, url, -1, wideUrl, (int)ARRAY_LEN(wideUrl)) == 0) {
        return qfalse;
    }

    memset(&parts, 0, sizeof(parts));
    parts.dwStructSize = sizeof(parts);
    parts.lpszHostName = host;
    parts.dwHostNameLength = (DWORD)ARRAY_LEN(host);
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = (DWORD)ARRAY_LEN(path);

    if (!WinHttpCrackUrl(wideUrl, 0, 0, &parts)) {
        return qfalse;
    }
    if (parts.nScheme != INTERNET_SCHEME_HTTP && parts.nScheme != INTERNET_SCHEME_HTTPS) {
        return qfalse;
    }

    session = WinHttpOpen(L"quakezero", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                          WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        return qfalse;
    }
    WinHttpSetTimeouts(session, 10000, 10000, 15000, 30000);

    connection = WinHttpConnect(session, host, parts.nPort, 0);
    if (!connection) {
        goto done;
    }

    request = WinHttpOpenRequest(connection, L"GET", path, NULL, WINHTTP_NO_REFERER,
                                 WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
    if (!request) {
        goto done;
    }
    {
        DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;

        if (!WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy))) {
            goto done;
        }
    }

    if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request, NULL)) {
        goto done;
    }

    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX) ||
        status != 200) {
        goto done;
    }

    out = Sys_FOpen(ospath, "wb");
    if (!out) {
        goto done;
    }

    for (;;) {
        available = 0;
        if (!WinHttpQueryDataAvailable(request, &available)) {
            goto done;
        }
        if (!available) {
            break;
        }
        while (available > 0) {
            DWORD want = available > sizeof(buffer) ? (DWORD)sizeof(buffer) : available;

            if (!WinHttpReadData(request, buffer, want, &read) || read == 0) {
                goto done;
            }
            if (maxBytes > 0 && total + (int)read > maxBytes) {
                goto done;
            }
            if (fwrite(buffer, 1, read, out) != read) {
                goto done;
            }
            total += (int)read;
            available -= read;
        }
    }

    ok = total > 0 ? qtrue : qfalse;

done:
    if (out) {
        fclose(out);
    }
    if (request) {
        WinHttpCloseHandle(request);
    }
    if (connection) {
        WinHttpCloseHandle(connection);
    }
    if (session) {
        WinHttpCloseHandle(session);
    }
    if (!ok) {
        remove(ospath);
    }

    return ok;
}

typedef struct {
    HANDLE process;
    HANDLE input;
} sysPipe_t;

static void Sys_PipeQuote(char* line, int size, const char* arg) {
    int n = (int)strlen(line);
    int slashes = 0;

    if (n + 2 >= size) {
        return;
    }
    if (n) {
        line[n++] = ' ';
    }
    line[n++] = '"';
    for (; *arg && n + 4 < size; arg++) {
        if (*arg == '\\') {
            slashes++;
        } else {
            if (*arg == '"') {
                while (slashes-- > -1 && n + 4 < size) {
                    line[n++] = '\\';
                }
            }
            slashes = 0;
        }
        line[n++] = *arg;
    }
    while (slashes-- > 0 && n + 4 < size) {
        line[n++] = '\\';
    }
    line[n++] = '"';
    line[n] = '\0';
}

void* Sys_PipeOpen(const char* const* argv, const char* logPath) {
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOEXA si;
    PROCESS_INFORMATION pi;
    HANDLE readEnd, writeEnd, log;
    HANDLE inherit[2];
    SIZE_T attrSize = 0;
    char line[4096];
    sysPipe_t* p = NULL;
    BOOL ok = FALSE;
    int i;

    Com_Memset(&sa, 0, sizeof(sa));
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&readEnd, &writeEnd, &sa, 1 << 20)) {
        return NULL;
    }
    SetHandleInformation(writeEnd, HANDLE_FLAG_INHERIT, 0);
    log = CreateFileA(logPath, GENERIC_WRITE, FILE_SHARE_READ, &sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (log == INVALID_HANDLE_VALUE) {
        CloseHandle(readEnd);
        CloseHandle(writeEnd);
        return NULL;
    }
    inherit[0] = readEnd;
    inherit[1] = log;
    Com_Memset(&si, 0, sizeof(si));
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = readEnd;
    si.StartupInfo.hStdOutput = log;
    si.StartupInfo.hStdError = log;
    line[0] = '\0';
    for (i = 0; argv[i]; i++) {
        Sys_PipeQuote(line, sizeof(line), argv[i]);
    }
    InitializeProcThreadAttributeList(NULL, 1, 0, &attrSize);
    si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)malloc(attrSize);
    if (si.lpAttributeList && InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attrSize)) {
        if (UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit),
                                      NULL, NULL)) {
            ok = CreateProcessA(argv[0], line, NULL, NULL, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, NULL, NULL,
                                &si.StartupInfo, &pi);
        }
        DeleteProcThreadAttributeList(si.lpAttributeList);
    }
    free(si.lpAttributeList);
    CloseHandle(readEnd);
    CloseHandle(log);
    if (ok) {
        CloseHandle(pi.hThread);
        p = (sysPipe_t*)malloc(sizeof(*p));
    }
    if (!p) {
        if (ok) {
            CloseHandle(pi.hProcess);
        }
        CloseHandle(writeEnd);
        DeleteFileA(logPath);
        return NULL;
    }
    p->process = pi.hProcess;
    p->input = writeEnd;
    return p;
}

qboolean Sys_PipeWrite(void* pipe, const void* data, int size) {
    sysPipe_t* p = (sysPipe_t*)pipe;
    const char* c = (const char*)data;

    while (size > 0) {
        DWORD written = 0;

        if (!WriteFile(p->input, c, (DWORD)size, &written, NULL) || !written) {
            return qfalse;
        }
        c += written;
        size -= (int)written;
    }
    return qtrue;
}

qboolean Sys_PipeAlive(void* pipe) {
    return WaitForSingleObject(((sysPipe_t*)pipe)->process, 0) == WAIT_TIMEOUT ? qtrue : qfalse;
}

void Sys_PipeKill(void* pipe) {
    TerminateProcess(((sysPipe_t*)pipe)->process, 1);
}

static HANDLE sys_sharedHandle;

void* Sys_SharedOpen(const char* name, int size, qboolean create) {
    char full[128];
    void* view;

    Com_sprintf(full, sizeof(full), "Local\\qz_%s", name);
    sys_sharedHandle = create ? CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)size, full)
                              : OpenFileMappingA(FILE_MAP_ALL_ACCESS, FALSE, full);
    if (!sys_sharedHandle) {
        return NULL;
    }
    view = MapViewOfFile(sys_sharedHandle, FILE_MAP_ALL_ACCESS, 0, 0, (SIZE_T)size);
    if (!view) {
        CloseHandle(sys_sharedHandle);
        sys_sharedHandle = NULL;
    }
    return view;
}

void Sys_SharedClose(void* view) {
    UnmapViewOfFile(view);
    CloseHandle(sys_sharedHandle);
    sys_sharedHandle = NULL;
}

void* Sys_SignalOpen(const char* name, qboolean create) {
    char full[128];

    Com_sprintf(full, sizeof(full), "Local\\qz_%s", name);
    return create ? CreateEventA(NULL, FALSE, FALSE, full) : OpenEventA(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, full);
}

void Sys_SignalRaise(void* signal) {
    if (signal) {
        SetEvent(signal);
    }
}

void Sys_SignalWait(void* signal, int msec) {
    if (signal) {
        WaitForSingleObject(signal, (DWORD)msec);
    } else {
        Sleep(1);
    }
}

void Sys_SignalClose(void* signal) {
    if (signal) {
        CloseHandle(signal);
    }
}

int Sys_PipeClose(void* pipe) {
    sysPipe_t* p = (sysPipe_t*)pipe;
    DWORD code = 1;

    CloseHandle(p->input);
    WaitForSingleObject(p->process, INFINITE);
    GetExitCodeProcess(p->process, &code);
    CloseHandle(p->process);
    free(p);
    return (int)code;
}

void* Sys_ThreadCreate(void (*function)(void*), void* argument) {
    sysThreadStart_t* start = (sysThreadStart_t*)malloc(sizeof(*start));
    HANDLE handle;
    DWORD id;

    if (!start) {
        return NULL;
    }
    start->function = function;
    start->argument = argument;

    handle = CreateThread(NULL, 0, Sys_ThreadEntry, start, 0, &id);
    if (!handle) {
        free(start);
        return NULL;
    }
    return (void*)handle;
}
void* Sys_MutexCreate(void) {
    CRITICAL_SECTION* section = (CRITICAL_SECTION*)calloc(1, sizeof(CRITICAL_SECTION));

    if (section) {
        InitializeCriticalSection(section);
    }
    return section;
}

void Sys_MutexLock(void* mutex) {
    EnterCriticalSection((CRITICAL_SECTION*)mutex);
}

void Sys_MutexUnlock(void* mutex) {
    LeaveCriticalSection((CRITICAL_SECTION*)mutex);
}

void* Sys_SemaphoreCreate(void) {
    return (void*)CreateSemaphore(NULL, 0, 0x7fffffff, NULL);
}

void Sys_SemaphorePost(void* semaphore) {
    ReleaseSemaphore((HANDLE)semaphore, 1, NULL);
}

void Sys_SemaphoreWait(void* semaphore) {
    WaitForSingleObject((HANDLE)semaphore, INFINITE);
}

void Sys_ThreadYield(void) {
    SwitchToThread();
}

int Sys_ProcessorCount(void) {
    SYSTEM_INFO info;

    GetSystemInfo(&info);
    return (int)info.dwNumberOfProcessors;
}

qboolean Sys_RandomBytes(byte* string, int len) {
    HCRYPTPROV prov;

    if (!CryptAcquireContext(&prov, NULL, NULL,
                             PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        return qfalse;
    }

    if (!CryptGenRandom(prov, len, (BYTE*)string)) {
        CryptReleaseContext(prov, 0);
        return qfalse;
    }
    CryptReleaseContext(prov, 0);
    return qtrue;
}

char* Sys_GetCurrentUser(void) {
    static char s_userName[1024];
    unsigned long size = sizeof(s_userName);

    if (!GetUserName(s_userName, &size))
        strcpy(s_userName, "player");

    if (!s_userName[0]) {
        strcpy(s_userName, "player");
    }

    return s_userName;
}

#define MEM_THRESHOLD 96 * 1024 * 1024

void Sys_Beep(void) {
    MessageBeep(MB_OK);
}

qboolean Sys_LowPhysicalMemory(void) {
    MEMORYSTATUS stat;
    GlobalMemoryStatus(&stat);
    return (stat.dwTotalPhys <= MEM_THRESHOLD) ? qtrue : qfalse;
}

void* Sys_ReserveMemory(size_t size) {
    return VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_READWRITE);
}

qboolean Sys_CommitMemory(void* data, size_t size) {
    return VirtualAlloc(data, size, MEM_COMMIT, PAGE_READWRITE) ? qtrue : qfalse;
}

qboolean Sys_PathIsDir(const char* path) {
    DWORD attributes = GetFileAttributesA(path);

    return (qboolean)(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY));
}

const char* Sys_Basename(char* path) {
    static char base[MAX_OSPATH] = {0};
    int length;

    length = strlen(path) - 1;

    while (length > 0 && (path[length] == '\\' || path[length] == '/'))
        length--;

    while (length > 0 && path[length - 1] != '\\' && path[length - 1] != '/')
        length--;

    Q_strncpyz(base, &path[length], sizeof(base));

    length = strlen(base) - 1;

    while (length > 0 && (base[length] == '\\' || base[length] == '/'))
        base[length--] = '\0';

    return base;
}

const char* Sys_Dirname(char* path) {
    static char dir[MAX_OSPATH] = {0};
    int length;

    Q_strncpyz(dir, path, sizeof(dir));
    length = strlen(dir) - 1;

    while (length > 0 && dir[length] != '\\' && dir[length] != '/')
        length--;

    dir[length] = '\0';

    return dir;
}

FILE* Sys_FOpen(const char* ospath, const char* mode) {
    size_t length;

    length = strlen(ospath);
    if (length == 0 || ospath[length - 1] == ' ' || ospath[length - 1] == '.') {
        return NULL;
    }

    return fopen(ospath, mode);
}

qboolean Sys_Mkdir(const char* path) {
    if (!CreateDirectory(path, NULL)) {
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return qfalse;
    }

    return qtrue;
}

FILE* Sys_Mkfifo(const char* ospath) {
    return NULL;
}

char* Sys_Cwd(void) {
    static char cwd[MAX_OSPATH];

    _getcwd(cwd, sizeof(cwd) - 1);
    cwd[MAX_OSPATH - 1] = 0;

    return cwd;
}

#define MAX_FOUND_FILES 0x1000

void Sys_ListFilteredFiles(const char* basedir, char* subdirs, char* filter, char** list, int* numfiles) {
    char search[MAX_OSPATH], newsubdirs[MAX_OSPATH];
    char filename[MAX_OSPATH];
    intptr_t findhandle;
    struct _finddata_t findinfo;

    if (*numfiles >= MAX_FOUND_FILES - 1) {
        return;
    }

    if (basedir[0] == '\0') {
        return;
    }

    if (strlen(subdirs)) {
        Com_sprintf(search, sizeof(search), "%s\\%s\\*", basedir, subdirs);
    } else {
        Com_sprintf(search, sizeof(search), "%s\\*", basedir);
    }

    findhandle = _findfirst(search, &findinfo);
    if (findhandle == -1) {
        return;
    }

    do {
        if (findinfo.attrib & _A_SUBDIR) {
            if (Q_stricmp(findinfo.name, ".") && Q_stricmp(findinfo.name, "..")) {
                if (strlen(subdirs)) {
                    Com_sprintf(newsubdirs, sizeof(newsubdirs), "%s\\%s", subdirs, findinfo.name);
                } else {
                    Com_sprintf(newsubdirs, sizeof(newsubdirs), "%s", findinfo.name);
                }
                Sys_ListFilteredFiles(basedir, newsubdirs, filter, list, numfiles);
            }
        }
        if (*numfiles >= MAX_FOUND_FILES - 1) {
            break;
        }
        Com_sprintf(filename, sizeof(filename), "%s\\%s", subdirs, findinfo.name);
        if (!Com_FilterPath(filter, filename, qfalse))
            continue;
        list[*numfiles] = CopyString(filename);
        (*numfiles)++;
    } while (_findnext(findhandle, &findinfo) != -1);

    _findclose(findhandle);
}

static qboolean strgtr(const char* s0, const char* s1) {
    int l0, l1, i;

    l0 = strlen(s0);
    l1 = strlen(s1);

    if (l1 < l0) {
        l0 = l1;
    }

    for (i = 0; i < l0; i++) {
        if (s1[i] > s0[i]) {
            return qtrue;
        }
        if (s1[i] < s0[i]) {
            return qfalse;
        }
    }
    return qfalse;
}

char** Sys_ListFiles(const char* directory, const char* extension, char* filter, int* numfiles, qboolean wantsubs) {
    char search[MAX_OSPATH];
    int nfiles;
    char** listCopy;
    char* list[MAX_FOUND_FILES];
    struct _finddata_t findinfo;
    intptr_t findhandle;
    int flag;
    int i;
    int extLen;

    if (filter) {
        nfiles = 0;
        Sys_ListFilteredFiles(directory, "", filter, list, &nfiles);

        list[nfiles] = 0;
        *numfiles = nfiles;

        if (!nfiles)
            return NULL;

        listCopy = Z_Malloc((nfiles + 1) * sizeof(*listCopy));
        for (i = 0; i < nfiles; i++) {
            listCopy[i] = list[i];
        }
        listCopy[i] = NULL;

        return listCopy;
    }

    if (directory[0] == '\0') {
        *numfiles = 0;
        return NULL;
    }

    if (!extension) {
        extension = "";
    }

    if (extension[0] == '/' && extension[1] == 0) {
        extension = "";
        flag = 0;
    } else {
        flag = _A_SUBDIR;
    }

    extLen = strlen(extension);

    Com_sprintf(search, sizeof(search), "%s\\*%s", directory, extension);

    nfiles = 0;

    findhandle = _findfirst(search, &findinfo);
    if (findhandle == -1) {
        *numfiles = 0;
        return NULL;
    }

    do {
        if ((!wantsubs && flag ^ (findinfo.attrib & _A_SUBDIR)) || (wantsubs && findinfo.attrib & _A_SUBDIR)) {
            if (*extension) {
                if (strlen(findinfo.name) < extLen ||
                    Q_stricmp(
                        findinfo.name + strlen(findinfo.name) - extLen,
                        extension)) {
                    continue;
                }
            }
            if (nfiles == MAX_FOUND_FILES - 1) {
                break;
            }
            list[nfiles] = CopyString(findinfo.name);
            nfiles++;
        }
    } while (_findnext(findhandle, &findinfo) != -1);

    list[nfiles] = 0;

    _findclose(findhandle);

    *numfiles = nfiles;

    if (!nfiles) {
        return NULL;
    }

    listCopy = Z_Malloc((nfiles + 1) * sizeof(*listCopy));
    for (i = 0; i < nfiles; i++) {
        listCopy[i] = list[i];
    }
    listCopy[i] = NULL;

    do {
        flag = 0;
        for (i = 1; i < nfiles; i++) {
            if (strgtr(listCopy[i - 1], listCopy[i])) {
                char* temp = listCopy[i];
                listCopy[i] = listCopy[i - 1];
                listCopy[i - 1] = temp;
                flag = 1;
            }
        }
    } while (flag);

    return listCopy;
}

void Sys_FreeFileList(char** list) {
    int i;

    if (!list) {
        return;
    }

    for (i = 0; list[i]; i++) {
        Z_Free(list[i]);
    }

    Z_Free(list);
}

void Sys_Sleep(int msec) {
    if (msec == 0)
        return;

    if (msec < 0)
        return;

    Sleep(msec);
}

void Sys_ErrorDialog(const char* error) {
    Sys_Print(va("%s\n", error));

    if (Sys_Dialog(DT_YES_NO, va("%s. Copy console log to clipboard?", error),
                   "Error") == DR_YES) {
        HGLOBAL memoryHandle;
        char* clipMemory;

        memoryHandle = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, CON_LogSize() + 1);
        clipMemory = (char*)GlobalLock(memoryHandle);

        if (clipMemory) {
            char* p = clipMemory;
            char buffer[1024];
            unsigned int size;

            while ((size = CON_LogRead(buffer, sizeof(buffer))) > 0) {
                Com_Memcpy(p, buffer, size);
                p += size;
            }

            *p = '\0';

            if (OpenClipboard(NULL) && EmptyClipboard())
                SetClipboardData(CF_TEXT, memoryHandle);

            GlobalUnlock(clipMemory);
            CloseClipboard();
        }
    }
}

dialogResult_t Sys_Dialog(dialogType_t type, const char* message, const char* title) {
    UINT uType;

    switch (type) {
        default:
        case DT_INFO:
            uType = MB_ICONINFORMATION | MB_OK;
            break;
        case DT_WARNING:
            uType = MB_ICONWARNING | MB_OK;
            break;
        case DT_ERROR:
            uType = MB_ICONERROR | MB_OK;
            break;
        case DT_YES_NO:
            uType = MB_ICONQUESTION | MB_YESNO;
            break;
        case DT_OK_CANCEL:
            uType = MB_ICONWARNING | MB_OKCANCEL;
            break;
    }

    switch (MessageBox(NULL, message, title, uType)) {
        default:
        case IDOK:
            return DR_OK;
        case IDCANCEL:
            return DR_CANCEL;
        case IDYES:
            return DR_YES;
        case IDNO:
            return DR_NO;
    }
}

void Sys_GLimpSafeInit(void) {
}

void Sys_GLimpInit(void) {
}

typedef BOOL(WINAPI* sysSetProcessInformation_t)(HANDLE, int, LPVOID, DWORD);

static void Sys_NoPowerThrottle(void) {
    struct {
        ULONG version;
        ULONG controlMask;
        ULONG stateMask;
    } state = {1, 0x1 | 0x4, 0};
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    sysSetProcessInformation_t setInformation;

    if (!kernel) {
        return;
    }
    setInformation = (sysSetProcessInformation_t)(void*)GetProcAddress(kernel, "SetProcessInformation");
    if (setInformation) {
        setInformation(GetCurrentProcess(), 4, &state, sizeof(state));
    }
}

void Sys_PlatformInit(void) {
    TIMECAPS ptc;

    Sys_CrashInit();

    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);

    Sys_SetFloatEnv();

    if (timeGetDevCaps(&ptc, sizeof(ptc)) == MMSYSERR_NOERROR) {
        timerResolution = ptc.wPeriodMin;

        if (timerResolution > 1) {
            Com_Printf(
                "Warning: Minimum supported timer resolution is %ums "
                "on this system, recommended resolution 1ms\n",
                timerResolution);
        }

        timeBeginPeriod(timerResolution);
    } else
        timerResolution = 0;

    Sys_NoPowerThrottle();
}

void Sys_PlatformExit(void) {
    if (timerResolution)
        timeEndPeriod(timerResolution);
}

void Sys_SetEnv(const char* name, const char* value) {
    if (value)
        _putenv(va("%s=%s", name, value));
    else
        _putenv(va("%s=", name));
}

void Sys_BackgroundPriority(void) {
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
}

void Sys_SetPriority(int level) {
    static const DWORD classes[] = {NORMAL_PRIORITY_CLASS, ABOVE_NORMAL_PRIORITY_CLASS, HIGH_PRIORITY_CLASS};

    SetPriorityClass(GetCurrentProcess(), classes[level < 0 ? 0 : level > 2 ? 2 : level]);
}

int Sys_PID(void) {
    return GetCurrentProcessId();
}

qboolean Sys_PIDIsRunning(int pid) {
    DWORD processes[1024];
    DWORD numBytes, numProcesses;
    int i;

    if (!EnumProcesses(processes, sizeof(processes), &numBytes))
        return qfalse;

    numProcesses = numBytes / sizeof(DWORD);

    for (i = 0; i < numProcesses; i++) {
        if (processes[i] == pid)
            return qtrue;
    }

    return qfalse;
}

qboolean Sys_ProcessExited(int pid) {
    static HANDLE process;
    static int opened;

    if (opened != pid) {
        if (process) {
            CloseHandle(process);
        }
        process = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)pid);
        opened = pid;
    }
    return (qboolean)(process && WaitForSingleObject(process, 0) == WAIT_OBJECT_0);
}

qboolean Sys_DllExtension(const char* name) {
    return COM_CompareExtension(name, DLL_EXT);
}

#define LAUNCHER_WAIT_MS 2000

static qboolean Sys_LauncherAt(const wchar_t* dir, wchar_t* launcher, size_t size) {
    DWORD attributes;

    if (_snwprintf(launcher, size - 1, L"%ls\\quakezero-launcher.exe", dir) < 0) {
        return qfalse;
    }
    launcher[size - 1] = L'\0';
    attributes = GetFileAttributesW(launcher);
    return (qboolean)(attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY));
}

static qboolean Sys_StartLauncher(const wchar_t* args, DWORD wait) {
    static wchar_t dir[1024], launcher[1024];
    const wchar_t* mode;
    wchar_t* slash;
    wchar_t* line;
    size_t size;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD n, code = 0;
    BOOL started;

    n = GetModuleFileNameW(NULL, dir, ARRAY_LEN(dir));
    if (!n || n >= ARRAY_LEN(dir) || !(slash = wcsrchr(dir, L'\\'))) {
        return qfalse;
    }
    mode = wcsstr(slash, L"-vulkan") ? L"vulkan" : L"opengl";
    *slash = L'\0';
    if (!Sys_LauncherAt(dir, launcher, ARRAY_LEN(launcher))) {
        if (!(slash = wcsrchr(dir, L'\\')) || _wcsicmp(slash + 1, L"bin")) {
            return qfalse;
        }
        *slash = L'\0';
        if (!Sys_LauncherAt(dir, launcher, ARRAY_LEN(launcher))) {
            return qfalse;
        }
    }
    size = wcslen(launcher) + wcslen(args) + 32;
    line = malloc(size * sizeof(wchar_t));
    if (!line) {
        return qfalse;
    }
    _snwprintf(line, size, L"\"%ls\" --renderer %ls %ls", launcher, mode, args);
    line[size - 1] = L'\0';
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    started = CreateProcessW(launcher, line, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi);
    free(line);
    if (!started) {
        return qfalse;
    }
    CloseHandle(pi.hThread);
    if (wait && WaitForSingleObject(pi.hProcess, wait) == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &code);
    }
    CloseHandle(pi.hProcess);
    return code == 0 ? qtrue : qfalse;
}

qboolean Sys_LauncherHandoff(int argc, char** argv) {
    const wchar_t* p = GetCommandLineW();

    (void)argc;
    (void)argv;
    if (GetEnvironmentVariableW(L"QUAKEZERO_LAUNCHER", NULL, 0)) {
        return qfalse;
    }
    if (*p == L'"') {
        for (p++; *p && *p != L'"'; p++) {
        }
        if (*p) {
            p++;
        }
    } else {
        while (*p && *p != L' ' && *p != L'\t') {
            p++;
        }
    }
    while (*p == L' ' || *p == L'\t') {
        p++;
    }
    return Sys_StartLauncher(p, LAUNCHER_WAIT_MS);
}

void Sys_GameLock(void) {
    CreateMutexW(NULL, FALSE, L"Local\\quakezero-game");
}

static qboolean sys_launcherOpened;

qboolean Sys_OpenLauncher(void) {
    sys_launcherOpened = Sys_StartLauncher(L"", 0);
    return sys_launcherOpened;
}

void Sys_ReturnToLauncher(void) {
    wchar_t value[16];
    DWORD n = GetEnvironmentVariableW(L"QUAKEZERO_LAUNCHER", value, ARRAY_LEN(value));

    if (!sys_launcherOpened && n && n < ARRAY_LEN(value) && !wcscmp(value, L"return")) {
        Sys_OpenLauncher();
    }
}

qboolean Sys_LauncherJoin(char* out, int size) {
    wchar_t path[MAX_OSPATH];
    DWORD n = GetEnvironmentVariableW(L"QUAKEZERO_JOIN", path, ARRAY_LEN(path));
    char text[128];
    FILE* f;
    size_t got;

    if (!n || n >= ARRAY_LEN(path)) {
        struct _stat64 st;

        if (!MultiByteToWideChar(CP_UTF8, 0, va("%s\\quakezero-join.txt", Cvar_VariableString("fs_basepath")), -1, path,
                                 ARRAY_LEN(path)) ||
            _wstat64(path, &st) != 0 || _time64(NULL) - st.st_mtime > 30) {
            return qfalse;
        }
    }
    if ((f = _wfopen(path, L"rb")) == NULL) {
        return qfalse;
    }
    got = fread(text, 1, sizeof(text) - 1, f);
    fclose(f);
    _wremove(path);
    text[got] = '\0';
    Q_strncpyz(out, text, size);
    return qtrue;
}

typedef BOOL(WINAPI* crashDump_t)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
                                  PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
typedef BOOL(WINAPI* crashWalk_t)(DWORD, HANDLE, HANDLE, LPSTACKFRAME64, PVOID, PREAD_PROCESS_MEMORY_ROUTINE64,
                                  PFUNCTION_TABLE_ACCESS_ROUTINE64, PGET_MODULE_BASE_ROUTINE64,
                                  PTRANSLATE_ADDRESS_ROUTINE64);
typedef BOOL(WINAPI* crashSymInit_t)(HANDLE, PCSTR, BOOL);
typedef DWORD(WINAPI* crashSymOptions_t)(DWORD);
typedef BOOL(WINAPI* crashSymFromAddr_t)(HANDLE, DWORD64, PDWORD64, PSYMBOL_INFO);
typedef BOOL(WINAPI* crashSymLine_t)(HANDLE, DWORD64, PDWORD, PIMAGEHLP_LINE64);
typedef BOOL(WINAPI* crashSymCleanup_t)(HANDLE);

typedef struct {
    EXCEPTION_POINTERS* info;
    DWORD thread;
} crashJob_t;

static volatile LONG crashBusy;
static DWORD crashMainThread;
static char crashText[65536];
static int crashLen;

static void Crash_Add(const char* fmt, ...) {
    va_list argptr;
    int n;

    if (crashLen >= (int)sizeof(crashText) - 1) {
        return;
    }
    va_start(argptr, fmt);
    n = Q_vsnprintf(crashText + crashLen, sizeof(crashText) - crashLen, fmt, argptr);
    va_end(argptr);
    if (n > 0) {
        crashLen += n;
        if (crashLen > (int)sizeof(crashText) - 1) {
            crashLen = (int)sizeof(crashText) - 1;
        }
    }
}

static const char* Crash_Module(DWORD64 address, DWORD64* base) {
    static char name[MAX_PATH];
    HMODULE module = NULL;
    char* slash;

    *base = 0;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCSTR)(DWORD_PTR)address, &module) ||
        !module || !GetModuleFileNameA(module, name, sizeof(name))) {
        return "?";
    }
    *base = (DWORD64)(DWORD_PTR)module;
    slash = strrchr(name, '\\');
    return slash ? slash + 1 : name;
}

static const char* Crash_CodeName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION:
        return "access violation";
    case EXCEPTION_STACK_OVERFLOW:
        return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO:
        return "integer divide by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION:
        return "illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION:
        return "privileged instruction";
    case EXCEPTION_IN_PAGE_ERROR:
        return "in page error";
    case EXCEPTION_BREAKPOINT:
        return "breakpoint";
    case EXCEPTION_DATATYPE_MISALIGNMENT:
        return "misaligned data";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO:
        return "float divide by zero";
    case EXCEPTION_FLT_INVALID_OPERATION:
        return "float invalid operation";
    case 0xC0000374:
        return "heap corruption";
    case 0xC0000409:
        return "stack buffer overrun";
    case 0xC000000D:
        return "invalid parameter";
    case 0xE06D7363:
        return "C++ exception";
    case 0x40000015:
        return "abort";
    case 0xE0000001:
        return "pure virtual call";
    default:
        return "unknown";
    }
}

static HANDLE Crash_Open(const char* name) {
    char path[MAX_OSPATH];
    WCHAR wide[MAX_OSPATH];
    HANDLE file = INVALID_HANDLE_VALUE;
    int game;

    for (game = 1; game >= 0 && file == INVALID_HANDLE_VALUE; game--) {
        if (Sys_CrashPath(path, sizeof(path), name, game ? qtrue : qfalse) &&
            MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, (int)ARRAY_LEN(wide))) {
            file = CreateFileW(wide, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        }
    }
    return file;
}

static void Crash_Save(void) {
    HANDLE file = Crash_Open("crash.txt");
    DWORD written;

    if (file != INVALID_HANDLE_VALUE) {
        WriteFile(file, crashText, (DWORD)crashLen, &written, NULL);
        CloseHandle(file);
    }
}

static void Crash_Registers(const CONTEXT* c) {
#if defined(_M_X64) || defined(__x86_64__)
    Crash_Add("\nRegisters:\n  rip=%016llx rsp=%016llx rbp=%016llx\n", (unsigned long long)c->Rip,
              (unsigned long long)c->Rsp, (unsigned long long)c->Rbp);
    Crash_Add("  rax=%016llx rbx=%016llx rcx=%016llx rdx=%016llx\n", (unsigned long long)c->Rax,
              (unsigned long long)c->Rbx, (unsigned long long)c->Rcx, (unsigned long long)c->Rdx);
    Crash_Add("  rsi=%016llx rdi=%016llx r8=%016llx r9=%016llx\n", (unsigned long long)c->Rsi,
              (unsigned long long)c->Rdi, (unsigned long long)c->R8, (unsigned long long)c->R9);
#elif defined(_M_ARM64) || defined(__aarch64__)
    Crash_Add("\nRegisters:\n  pc=%016llx sp=%016llx fp=%016llx lr=%016llx\n", (unsigned long long)c->Pc,
              (unsigned long long)c->Sp, (unsigned long long)c->Fp, (unsigned long long)c->Lr);
#elif defined(_M_IX86) || defined(__i386__)
    Crash_Add("\nRegisters:\n  eip=%08lx esp=%08lx ebp=%08lx\n", c->Eip, c->Esp, c->Ebp);
    Crash_Add("  eax=%08lx ebx=%08lx ecx=%08lx edx=%08lx esi=%08lx edi=%08lx\n", c->Eax, c->Ebx, c->Ecx, c->Edx,
              c->Esi, c->Edi);
#endif
}

static void Crash_Write(EXCEPTION_POINTERS* info, DWORD thread) {
    HANDLE process = GetCurrentProcess();
    EXCEPTION_RECORD* record = info->ExceptionRecord;
    DWORD64 at = (DWORD64)(DWORD_PTR)record->ExceptionAddress, base;
    HMODULE help = LoadLibraryExA("dbghelp.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    crashDump_t dump = NULL;
    crashWalk_t walk = NULL;
    crashSymInit_t symInit = NULL;
    crashSymOptions_t symOptions = NULL;
    crashSymFromAddr_t symFromAddr = NULL;
    crashSymLine_t symLine = NULL;
    crashSymCleanup_t symCleanup = NULL;
    PFUNCTION_TABLE_ACCESS_ROUTINE64 tableAccess = NULL;
    PGET_MODULE_BASE_ROUTINE64 moduleBase = NULL;
    BOOL symbols = FALSE;
    STACKFRAME64 frame;
    CONTEXT context;
    DWORD machine;
    HANDLE file, snap;
    const char* module;
    int i;

    crashLen = Sys_CrashHeader(crashText, sizeof(crashText));
    Crash_Add("Exception: 0x%08lX %s", (unsigned long)record->ExceptionCode, Crash_CodeName(record->ExceptionCode));
    if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2) {
        Crash_Add(" %s 0x%llx",
                  record->ExceptionInformation[0] == 0 ? "reading" : record->ExceptionInformation[0] == 8 ? "executing" : "writing",
                  (unsigned long long)record->ExceptionInformation[1]);
    }
    module = Crash_Module(at, &base);
    Crash_Add("\nAddress: %s+0x%llx\nThread: %lu%s\n", module, (unsigned long long)(at - base), (unsigned long)thread,
              thread == crashMainThread ? " (main)" : "");
    Crash_Save();

    if (help) {
        dump = (crashDump_t)(void*)GetProcAddress(help, "MiniDumpWriteDump");
        walk = (crashWalk_t)(void*)GetProcAddress(help, "StackWalk64");
        symInit = (crashSymInit_t)(void*)GetProcAddress(help, "SymInitialize");
        symOptions = (crashSymOptions_t)(void*)GetProcAddress(help, "SymSetOptions");
        symFromAddr = (crashSymFromAddr_t)(void*)GetProcAddress(help, "SymFromAddr");
        symLine = (crashSymLine_t)(void*)GetProcAddress(help, "SymGetLineFromAddr64");
        symCleanup = (crashSymCleanup_t)(void*)GetProcAddress(help, "SymCleanup");
        tableAccess = (PFUNCTION_TABLE_ACCESS_ROUTINE64)(void*)GetProcAddress(help, "SymFunctionTableAccess64");
        moduleBase = (PGET_MODULE_BASE_ROUTINE64)(void*)GetProcAddress(help, "SymGetModuleBase64");
    }

    if (dump) {
        file = Crash_Open("crash.dmp");
        if (file != INVALID_HANDLE_VALUE) {
            MINIDUMP_EXCEPTION_INFORMATION exception;

            exception.ThreadId = thread;
            exception.ExceptionPointers = info;
            exception.ClientPointers = FALSE;
            dump(process, GetCurrentProcessId(), file, (MINIDUMP_TYPE)(MiniDumpNormal | MiniDumpWithThreadInfo), &exception,
                 NULL, NULL);
            CloseHandle(file);
        }
    }

    Crash_Registers(info->ContextRecord);

    if (symOptions) {
        symOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS | SYMOPT_NO_PROMPTS |
                   SYMOPT_LOAD_LINES);
    }
    if (symInit) {
        symbols = symInit(process, Sys_BinaryPath(), TRUE);
    }

    Crash_Add("\nStack:\n");
    context = *info->ContextRecord;
    Com_Memset(&frame, 0, sizeof(frame));
#if defined(_M_X64) || defined(__x86_64__)
    machine = IMAGE_FILE_MACHINE_AMD64;
    frame.AddrPC.Offset = context.Rip;
    frame.AddrFrame.Offset = context.Rbp;
    frame.AddrStack.Offset = context.Rsp;
#elif defined(_M_ARM64) || defined(__aarch64__)
    machine = IMAGE_FILE_MACHINE_ARM64;
    frame.AddrPC.Offset = context.Pc;
    frame.AddrFrame.Offset = context.Fp;
    frame.AddrStack.Offset = context.Sp;
#else
    machine = IMAGE_FILE_MACHINE_I386;
    frame.AddrPC.Offset = context.Eip;
    frame.AddrFrame.Offset = context.Ebp;
    frame.AddrStack.Offset = context.Esp;
#endif
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrFrame.Mode = AddrModeFlat;
    frame.AddrStack.Mode = AddrModeFlat;
    for (i = 0; i < 48; i++) {
        DWORD64 pc, look;

        if (walk && symbols) {
            if (!walk(machine, process, GetCurrentThread(), &frame, &context, NULL, tableAccess, moduleBase, NULL)) {
                break;
            }
            pc = frame.AddrPC.Offset;
        } else {
            if (i) {
                break;
            }
            pc = at;
        }
        if (!pc) {
            break;
        }
        look = i ? pc - 1 : pc;
        module = Crash_Module(pc, &base);
        Crash_Add("  %s+0x%llx", module, (unsigned long long)(pc - base));
        if (symbols && symFromAddr) {
            union {
                SYMBOL_INFO info;
                char space[sizeof(SYMBOL_INFO) + 256];
            } symbol;
            DWORD64 offset = 0;

            Com_Memset(&symbol, 0, sizeof(symbol));
            symbol.info.SizeOfStruct = sizeof(SYMBOL_INFO);
            symbol.info.MaxNameLen = 255;
            if (symFromAddr(process, look, &offset, &symbol.info) &&
                (!(symbol.info.Flags & SYMFLAG_EXPORT) || offset < 0x1000)) {
                IMAGEHLP_LINE64 line;
                DWORD column = 0;

                Crash_Add("  %s+0x%llx", symbol.info.Name, (unsigned long long)offset);
                Com_Memset(&line, 0, sizeof(line));
                line.SizeOfStruct = sizeof(line);
                if (symLine && symLine(process, look, &column, &line) && line.FileName) {
                    const char* name = strrchr(line.FileName, '\\');

                    Crash_Add(" (%s:%lu)", name ? name + 1 : line.FileName, (unsigned long)line.LineNumber);
                }
            }
        }
        Crash_Add("\n");
    }
    if (symbols && symCleanup) {
        symCleanup(process);
    }

    Crash_Add("\nModules:\n");
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32 entry;

        entry.dwSize = sizeof(entry);
        if (Module32First(snap, &entry)) {
            do {
                Crash_Add("  %016llx %7lu KB  %s\n", (unsigned long long)(DWORD_PTR)entry.modBaseAddr,
                          (unsigned long)(entry.modBaseSize / 1024), entry.szModule);
            } while (Module32Next(snap, &entry));
        }
        CloseHandle(snap);
    }

    Crash_Add("\nLast console lines:\n");
    crashLen += Sys_CrashTail(crashText + crashLen, (int)sizeof(crashText) - crashLen);
    Crash_Save();
    if (help) {
        FreeLibrary(help);
    }
}

static DWORD WINAPI Crash_Thread(LPVOID argument) {
    crashJob_t* job = (crashJob_t*)argument;

    Crash_Write(job->info, job->thread);
    return 0;
}

static void Crash_Report(EXCEPTION_POINTERS* info) {
    crashJob_t job;
    HANDLE thread;

    if (InterlockedExchange(&crashBusy, 1)) {
        return;
    }
    job.info = info;
    job.thread = GetCurrentThreadId();
    thread = CreateThread(NULL, 1024 * 1024, Crash_Thread, &job, 0, NULL);
    if (thread) {
        WaitForSingleObject(thread, 30000);
        CloseHandle(thread);
    } else {
        Crash_Write(info, job.thread);
    }
}

static void Crash_Here(DWORD code) {
    EXCEPTION_RECORD record;
    EXCEPTION_POINTERS info;
    CONTEXT context;

    Com_Memset(&record, 0, sizeof(record));
    Com_Memset(&context, 0, sizeof(context));
    RtlCaptureContext(&context);
    record.ExceptionCode = code;
#if defined(_M_X64) || defined(__x86_64__)
    record.ExceptionAddress = (PVOID)(DWORD_PTR)context.Rip;
#elif defined(_M_ARM64) || defined(__aarch64__)
    record.ExceptionAddress = (PVOID)(DWORD_PTR)context.Pc;
#else
    record.ExceptionAddress = (PVOID)(DWORD_PTR)context.Eip;
#endif
    info.ExceptionRecord = &record;
    info.ContextRecord = &context;
    Crash_Report(&info);
}

static void Crash_Again(EXCEPTION_POINTERS* info) {
    static char line[256];
    DWORD64 at = (DWORD64)(DWORD_PTR)info->ExceptionRecord->ExceptionAddress, base;
    const char* module = Crash_Module(at, &base);
    HANDLE file;
    char path[MAX_OSPATH];
    WCHAR wide[MAX_OSPATH];
    DWORD written;
    int len;

    if (!Sys_CrashPath(path, sizeof(path), "crash.txt", qtrue) ||
        !MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, (int)ARRAY_LEN(wide))) {
        return;
    }
    file = CreateFileW(wide, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    len = Sys_CrashAppend(line, sizeof(line), 0, "\nLater exception: 0x%08lX %s at %s+0x%llx, thread %lu\n",
                          (unsigned long)info->ExceptionRecord->ExceptionCode,
                          Crash_CodeName(info->ExceptionRecord->ExceptionCode), module, (unsigned long long)(at - base),
                          (unsigned long)GetCurrentThreadId());
    WriteFile(file, line, (DWORD)len, &written, NULL);
    CloseHandle(file);
}

static LONG WINAPI Crash_Filter(EXCEPTION_POINTERS* info) {
    if (crashBusy) {
        Crash_Again(info);
    } else {
        Crash_Report(info);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

#ifdef _MSC_VER
static void __cdecl Crash_InvalidParameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file,
                                           unsigned int line, uintptr_t reserved) {
    Crash_Here(0xC000000D);
    TerminateProcess(GetCurrentProcess(), 0xC000000D);
}

static void __cdecl Crash_PureCall(void) {
    Crash_Here(0xE0000001);
    TerminateProcess(GetCurrentProcess(), 0xE0000001);
}
#endif

void Sys_CrashInit(void) {
    if (!crashMainThread) {
        crashMainThread = GetCurrentThreadId();
    }
    SetUnhandledExceptionFilter(Crash_Filter);
#ifdef _MSC_VER
    _set_invalid_parameter_handler(Crash_InvalidParameter);
    _set_purecall_handler(Crash_PureCall);
    _set_abort_behavior(0, _WRITE_ABORT_MSG);
#endif
    signal(SIGABRT, Sys_SigHandler);
}

void Sys_CrashSignal(int sig) {
    EXCEPTION_POINTERS* info = NULL;

#ifdef _MSC_VER
    if (sig == SIGSEGV || sig == SIGILL || sig == SIGFPE) {
        info = (EXCEPTION_POINTERS*)_pxcptinfoptrs;
    }
#endif
    if (info && info->ExceptionRecord && info->ContextRecord) {
        Crash_Report(info);
    } else {
        Crash_Here(sig == SIGABRT ? 0x40000015 : 0xE0000000u | (DWORD)sig);
    }
}
