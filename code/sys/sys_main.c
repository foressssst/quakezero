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
#include <signal.h>
#include <stdlib.h>
#include <limits.h>
#include <sys/types.h>
#include <stdarg.h>
#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <time.h>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "sys_local.h"
#include "sys_loadlib.h"

#include "../qcommon/q_shared.h"
#include "../qcommon/qcommon.h"

#ifdef _WIN32
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
#endif

static char binaryPath[MAX_OSPATH] = {0};
static char binaryName[MAX_OSPATH] = {0};
static char installPath[MAX_OSPATH] = {0};

void Sys_SetBinaryPath(const char* path) {
    Q_strncpyz(binaryPath, path, sizeof(binaryPath));
}

char* Sys_BinaryPath(void) {
    return binaryPath;
}

const char* Sys_BinaryName(void) {
    return binaryName;
}

void Sys_SetDefaultInstallPath(const char* path) {
    Q_strncpyz(installPath, path, sizeof(installPath));
}

char* Sys_DefaultInstallPath(void) {
    if (*installPath)
        return installPath;
    else
        return Sys_Cwd();
}

#ifndef __APPLE__
char* Sys_DefaultAppPath(void) {
    return Sys_BinaryPath();
}
#endif

void Sys_In_Restart_f(void) {
    if (!SDL_WasInit(SDL_INIT_VIDEO)) {
        Com_Printf("in_restart: Cannot restart input while video is shutdown\n");
        return;
    }

    IN_Restart();
}

char* Sys_ConsoleInput(void) {
    return CON_Input();
}

void Sys_SetClipboardData(const char* text) {
    SDL_SetClipboardText(text);
}

void Sys_OpenURL(const char* url) {
    if (!SDL_OpenURL(url)) {
        Com_Printf("^3could not open %s: %s\n", url, SDL_GetError());
    }
}

char* Sys_GetClipboardData(void) {
    char* data = NULL;
    char* cliptext;

    if ((cliptext = SDL_GetClipboardText()) != NULL) {
        if (cliptext[0] != '\0') {
            size_t bufsize = strlen(cliptext) + 1;

            data = Z_Malloc(bufsize);
            Q_strncpyz(data, cliptext, bufsize);

            strtok(data, "\n\r\b");
        }
        SDL_free(cliptext);
    }
    return data;
}

#define PID_FILENAME "profile.pid"

static char* Sys_PIDFileName(const char* gamedir) {
    const char* homePath = Cvar_VariableString("fs_homepath");

    if (*homePath != '\0')
        return va("%s/%s/%s", homePath, gamedir, PID_FILENAME);

    return NULL;
}

void Sys_RemovePIDFile(const char* gamedir) {
    char* pidFile = Sys_PIDFileName(gamedir);

    if (pidFile != NULL)
        remove(pidFile);
}

qboolean Sys_WritePIDFile(const char* gamedir) {
    char* pidFile = Sys_PIDFileName(gamedir);
    FILE* f;
    qboolean stale = qfalse;

    if (pidFile == NULL)
        return qfalse;

    if ((f = fopen(pidFile, "r")) != NULL) {
        char pidBuffer[64] = {0};
        int pid;

        pid = fread(pidBuffer, sizeof(char), sizeof(pidBuffer) - 1, f);
        fclose(f);

        if (pid > 0) {
            pid = atoi(pidBuffer);
            if (!Sys_PIDIsRunning(pid))
                stale = qtrue;
        } else
            stale = qtrue;
    }

    if (FS_CreatePath(pidFile)) {
        return 0;
    }

    if ((f = fopen(pidFile, "w")) != NULL) {
        fprintf(f, "%d", Sys_PID());
        fclose(f);
    } else
        Com_Printf(S_COLOR_YELLOW "Couldn't write %s.\n", pidFile);

    return stale;
}

static __attribute__((noreturn)) void Sys_Exit(int exitCode) {
    CON_Shutdown();

    SDL_Quit();

    if (exitCode < 2 && com_fullyInitialized) {
        if (!com_demoWindowParent)
            Sys_RemovePIDFile(BASEGAME_DIR);
    }

    NET_Shutdown();

    Sys_PlatformExit();

    exit(exitCode);
}

void Sys_Quit(void) {
    Sys_Exit(0);
}

cpuFeatures_t Sys_GetProcessorFeatures(void) {
    cpuFeatures_t features = 0;

#if defined(__i386__) || defined(__x86_64__) || defined(_M_IX86) || defined(_M_X64)
    features |= CF_RDTSC;
#endif
    if (SDL_HasMMX())
        features |= CF_MMX;
    if (SDL_HasSSE())
        features |= CF_SSE;
    if (SDL_HasSSE2())
        features |= CF_SSE2;
    if (SDL_HasAltiVec())
        features |= CF_ALTIVEC;

    return features;
}

void Sys_Init(void) {
    Cmd_AddCommand("in_restart", Sys_In_Restart_f);
    Cvar_Set("arch", OS_STRING " " ARCH_STRING);
    Cvar_Set("username", Sys_GetCurrentUser());
}

void Sys_AnsiColorPrint(const char* msg) {
    static char buffer[MAXPRINTMSG];
    int length = 0;
    static int q3ToAnsi[8] =
        {
            30,
            31,
            32,
            33,
            34,
            36,
            35,
            0
        };

    while (*msg) {
        if (Q_IsColorString(msg) || *msg == '\n') {
            if (length > 0) {
                buffer[length] = '\0';
                fputs(buffer, stderr);
                length = 0;
            }

            if (*msg == '\n') {
                fputs("\033[0m\n", stderr);
                msg++;
            } else {
                int code = Q_ColorCodeIndex(*(msg + 1), qtrue);
                int ansi;

                if (code >= 0 && code < 8) {
                    ansi = q3ToAnsi[code];
                } else {
                    const float* rgb = Q_ColorFromCodeIndex(code);
                    int bits = (rgb[0] >= 0.5f) + 2 * (rgb[1] >= 0.5f) + 4 * (rgb[2] >= 0.5f);

                    ansi = (bits == 7) ? 0 : 30 + bits;
                }
                Com_sprintf(buffer, sizeof(buffer), "\033[%dm", ansi);
                fputs(buffer, stderr);
                msg += 2;
            }
        } else {
            if (length >= MAXPRINTMSG - 1)
                break;

            buffer[length] = *msg;
            length++;
            msg++;
        }
    }

    if (length > 0) {
        buffer[length] = '\0';
        fputs(buffer, stderr);
    }
}

static char crashTail[8192];
static int crashTailAt;
static qboolean crashTailFull;

static void Sys_CrashNote(const char* msg) {
    int at = crashTailAt;

    while (*msg) {
        crashTail[at] = *msg++;
        if (++at == (int)sizeof(crashTail)) {
            at = 0;
            crashTailFull = qtrue;
        }
    }
    crashTailAt = at;
}

int Sys_CrashAppend(char* out, int size, int len, const char* fmt, ...) {
    va_list argptr;
    int n;

    if (len < 0 || len >= size - 1) {
        return len;
    }
    va_start(argptr, fmt);
    n = Q_vsnprintf(out + len, (size_t)(size - len), fmt, argptr);
    va_end(argptr);
    if (n < 0) {
        out[len] = '\0';
        return len;
    }
    len += n;
    return len > size - 1 ? size - 1 : len;
}

static const char* Sys_CrashCvar(const char* name, const char* fallback) {
    const char* value = Cvar_VariableString(name);

    return *value ? value : fallback;
}

int Sys_CrashHeader(char* out, int size) {
    char stamp[32];
    time_t now = time(NULL);
    struct tm* local = localtime(&now);
    int len = 0;

    if (!local || !strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", local)) {
        Q_strncpyz(stamp, "?", sizeof(stamp));
    }
    len = Sys_CrashAppend(out, size, len, "Quake Zero crash report\n");
    len = Sys_CrashAppend(out, size, len, "Version: %s\n", Sys_CrashCvar("version", PRODUCT_VERSION_SHOWN));
    len = Sys_CrashAppend(out, size, len, "Time: %s\n", stamp);
    len = Sys_CrashAppend(out, size, len, "Map: %s\n", Sys_CrashCvar("mapname", "-"));
    len = Sys_CrashAppend(out, size, len, "Server: %s\n", Sys_CrashCvar("cl_currentServerAddress", "-"));
    len = Sys_CrashAppend(out, size, len, "Renderer: %s\n", Sys_CrashCvar("cl_renderer", "-"));
    return len;
}

static qboolean Sys_CrashSecret(const char* line, int length) {
    static const char word[] = "password";
    int i, j;

    for (i = 0; i + (int)sizeof(word) - 1 <= length; i++) {
        for (j = 0; word[j] && tolower((unsigned char)line[i + j]) == word[j]; j++) {
        }
        if (!word[j]) {
            return qtrue;
        }
    }
    return qfalse;
}

int Sys_CrashTail(char* out, int size) {
    int at = crashTailAt;
    int count = crashTailFull ? (int)sizeof(crashTail) : at;
    int start = crashTailFull ? at : 0;
    int first = 0, len = 0, i;
    qboolean skip = crashTailFull;

    if (size <= 1) {
        if (size == 1) {
            out[0] = '\0';
        }
        return 0;
    }
    while (first < count) {
        int end = first, length;
        const char* line;
        char piece[256];

        while (end < count && crashTail[(start + end) % (int)sizeof(crashTail)] != '\n') {
            end++;
        }
        length = end - first;
        if (length > (int)sizeof(piece) - 1) {
            length = (int)sizeof(piece) - 1;
        }
        for (i = 0; i < length; i++) {
            piece[i] = crashTail[(start + first + i) % (int)sizeof(crashTail)];
        }
        piece[length] = '\0';
        line = Sys_CrashSecret(piece, length) ? "(line hidden)" : piece;
        if (!skip && (end < count || length)) {
            len = Sys_CrashAppend(out, size, len, "%s\n", line);
        }
        skip = qfalse;
        first = end + 1;
    }
    return len;
}

qboolean Sys_CrashPath(char* out, int size, const char* name, qboolean game) {
    const char* home = Cvar_VariableString("fs_homepath");

    if (!*home) {
        home = Sys_BinaryPath();
    }
    if (!home || !*home) {
        return qfalse;
    }
    if (game) {
        Sys_CrashAppend(out, size, 0, "%s%c%s%c%s", home, PATH_SEP, BASEGAME_DIR, PATH_SEP, name);
    } else {
        Sys_CrashAppend(out, size, 0, "%s%c%s", home, PATH_SEP, name);
    }
    return qtrue;
}

void Sys_Print(const char* msg) {
    Sys_CrashNote(msg);
    CON_LogWrite(msg);
    CON_Print(msg);
}

void Sys_Error(const char* error, ...) {
    va_list argptr;
    char string[1024];

    va_start(argptr, error);
    Q_vsnprintf(string, sizeof(string), error, argptr);
    va_end(argptr);

    Sys_ErrorDialog(string);

    Sys_Exit(3);
}

#if 0
static __attribute__((format(printf, 1, 2))) void Sys_Warn(char* warning, ...)
{
	va_list argptr;
	char    string[1024];

	va_start(argptr, warning);
	Q_vsnprintf(string, sizeof(string), warning, argptr);
	va_end(argptr);

	CON_Print(va("Warning: %s", string));
}
#endif

int Sys_FileTime(char* path) {
    struct stat buf;

    if (stat(path, &buf) == -1)
        return -1;

    return buf.st_mtime;
}

void Sys_UnloadDll(void* dllHandle) {
    if (!dllHandle) {
        Com_Printf("Sys_UnloadDll(NULL)\n");
        return;
    }

    Sys_UnloadLibrary(dllHandle);
}

void* Sys_LoadDll(const char* name, qboolean useSystemLib) {
    void* dllhandle = NULL;

    if (!Sys_DllExtension(name)) {
        Com_Printf("Refusing to attempt to load library \"%s\": Extension not allowed.\n", name);
        return NULL;
    }

    if (useSystemLib) {
        Com_Printf("Trying to load \"%s\"...\n", name);
        dllhandle = Sys_LoadLibrary(name);
    }

    if (!dllhandle) {
        const char* topDir;
        char libPath[MAX_OSPATH];
        int len;

        topDir = Sys_BinaryPath();

        if (!*topDir)
            topDir = ".";

        len = Com_sprintf(libPath, sizeof(libPath), "%s%c%s", topDir, PATH_SEP, name);
        if (len < sizeof(libPath)) {
            Com_Printf("Trying to load \"%s\" from \"%s\"...\n", name, topDir);
            dllhandle = Sys_LoadLibrary(libPath);
        } else {
            Com_Printf("Skipping trying to load \"%s\" from \"%s\", file name is too long.\n", name, topDir);
        }

        if (!dllhandle) {
            const char* basePath = Cvar_VariableString("fs_basepath");

            if (!basePath || !*basePath)
                basePath = ".";

            if (FS_FilenameCompare(topDir, basePath)) {
                len = Com_sprintf(libPath, sizeof(libPath), "%s%c%s", basePath, PATH_SEP, name);
                if (len < sizeof(libPath)) {
                    Com_Printf("Trying to load \"%s\" from \"%s\"...\n", name, basePath);
                    dllhandle = Sys_LoadLibrary(libPath);
                } else {
                    Com_Printf("Skipping trying to load \"%s\" from \"%s\", file name is too long.\n", name, basePath);
                }
            }

            if (!dllhandle)
                Com_Printf("Loading \"%s\" failed\n", name);
        }
    }

    return dllhandle;
}

void* Sys_LoadGameDll(const char* name,
                      vmMainProc* entryPoint,
                      intptr_t (*systemcalls)(intptr_t, ...)) {
    void* libHandle;
    void (*dllEntry)(intptr_t (*syscallptr)(intptr_t, ...));

    assert(name);

    if (!Sys_DllExtension(name)) {
        Com_Printf("Refusing to attempt to load library \"%s\": Extension not allowed.\n", name);
        return NULL;
    }

    Com_Printf("Loading dll file %s\n", name);
    libHandle = Sys_LoadLibrary(name);

    if (!libHandle) {
        Com_Printf("Sys_LoadGameDll(%s) failed:\n\"%s\"\n", name, Sys_LibraryError());
        return NULL;
    }

    dllEntry = Sys_LoadFunction(libHandle, "dllEntry");
    *entryPoint = Sys_LoadFunction(libHandle, "vmMain");

    if (!*entryPoint || !dllEntry) {
        Com_Printf("Sys_LoadGameDll(%s) failed to find vmMain function:\n\"%s\" !\n", name, Sys_LibraryError());
        Sys_UnloadLibrary(libHandle);

        return NULL;
    }

    Com_DPrintf("Sys_LoadGameDll(%s) found vmMain function at %p\n", name, *entryPoint);
    dllEntry(systemcalls);

    return libHandle;
}

void Sys_ParseArgs(int argc, char** argv) {
    if (argc == 2) {
        if (!strcmp(argv[1], "--version") ||
            !strcmp(argv[1], "-v")) {
            fprintf(stdout, FULL_PRODUCT_VERSION " client\n");
            Sys_Exit(0);
        }
    }
}

char* Sys_ParseProtocolUri(const char* uri) {
    if (Q_strncmp(uri, PROTOCOL_HANDLER ":", strlen(PROTOCOL_HANDLER ":"))) {
        Com_Printf("Sys_ParseProtocolUri: unsupported protocol.\n");
        return NULL;
    }
    uri += strlen(PROTOCOL_HANDLER ":");
    if (!Q_strncmp(uri, "//", strlen("//"))) {
        uri += strlen("//");
    }
    Com_Printf("Sys_ParseProtocolUri: %s\n", uri);

    if (!Q_strncmp(uri, "connect/", strlen("connect/"))) {
        int i, bufsize;
        char* out;

        uri += strlen("connect/");
        if (*uri == '\0' || *uri == '?') {
            Com_Printf("Sys_ParseProtocolUri: missing argument.\n");
            return NULL;
        }

        for (i = 0; uri[i] != '\0'; i++) {
            if (uri[i] == '?') {
                break;
            }

            if (isalpha(uri[i]) == 0 && isdigit(uri[i]) == 0 && uri[i] != '.' && uri[i] != ':' && uri[i] != '-' && uri[i] != '[' && uri[i] != ']') {
                Com_Printf("Sys_ParseProtocolUri: hostname contains unsupported character.\n");
                return NULL;
            }
        }

        bufsize = strlen("connect ") + i + 1;
        out = malloc(bufsize);
        strcpy(out, "connect ");
        strncat(out, uri, i);
        return out;
    } else {
        Com_Printf("Sys_ParseProtocolUri: unsupported command.\n");
        return NULL;
    }
}

#ifndef DEFAULT_BASEDIR
#ifdef __APPLE__
#define DEFAULT_BASEDIR Sys_StripAppBundle(Sys_BinaryPath())
#else
#define DEFAULT_BASEDIR Sys_BinaryPath()
#endif
#endif

static qboolean Sys_PathAbsolute(const char* path) {
#ifdef _WIN32
    if (path[0] && path[1] == ':') {
        return qtrue;
    }
    return (qboolean)(path[0] == '\\' || path[0] == '/');
#else
    return (qboolean)(path[0] == '/');
#endif
}

static const char* Sys_LayoutRoot(const char* dir) {
    static char root[MAX_OSPATH];
    char copy[MAX_OSPATH];
    char probe[MAX_OSPATH];

    Q_strncpyz(copy, dir, sizeof(copy));
    if (Q_stricmp(Sys_Basename(copy), "bin")) {
        return dir;
    }
    Q_strncpyz(copy, dir, sizeof(copy));
    Q_strncpyz(root, Sys_Dirname(copy), sizeof(root));
    Com_sprintf(probe, sizeof(probe), "%s%c" BASEGAME_DIR, root, PATH_SEP);
    if (Sys_PathIsDir(probe)) {
        return root;
    }
    Com_sprintf(probe, sizeof(probe), "%s%c" BASEGAME_DIR_RETAIL, root, PATH_SEP);
    return Sys_PathIsDir(probe) ? root : dir;
}

static qboolean Sys_IsCrash(int signal) {
    switch (signal) {
    case SIGSEGV:
    case SIGILL:
    case SIGFPE:
    case SIGABRT:
#ifdef SIGBUS
    case SIGBUS:
#endif
#ifdef SIGTRAP
    case SIGTRAP:
#endif
        return qtrue;
    default:
        return qfalse;
    }
}

static volatile sig_atomic_t sys_quitSignal = 0;

void Sys_QuitSignalHandler(int signal) {
    if (!sys_quitSignal) {
        sys_quitSignal = signal;
    }
}

void Sys_SigHandler(int signal) {
    static qboolean signalcaught = qfalse;

    if (signalcaught) {
        fprintf(stderr, "DOUBLE SIGNAL FAULT: Received signal %d, exiting...\n",
                signal);
    } else {
        signalcaught = qtrue;
        if (Sys_IsCrash(signal)) {
            Sys_CrashSignal(signal);
        }
        VM_Forced_Unload_Start();
        CL_Shutdown(va("Received signal %d", signal), qtrue, qtrue);
        SV_Shutdown(va("Received signal %d", signal));
        VM_Forced_Unload_Done();
    }

    if (signal == SIGTERM || signal == SIGINT)
        Sys_Exit(1);
    else
        Sys_Exit(2);
}

int main(int argc, char** argv) {
    int i;
    char* commandLine;
    int commandLineSize = MAX_STRING_CHARS;
#ifdef PROTOCOL_HANDLER
    char* protocolCommand = NULL;
#endif

    if (Sys_LauncherHandoff(argc, argv)) {
        return 0;
    }
    Sys_GameLock();

    extern void Sys_LaunchAutoupdater(int argc, char** argv);
    Sys_LaunchAutoupdater(argc, argv);

#if !SDL_VERSION_ATLEAST(MINSDL_MAJOR, MINSDL_MINOR, MINSDL_PATCH)
#error A more recent version of SDL is required
#endif

    int ver = SDL_GetVersion();

#define MINSDL_VERSION    \
    XSTRING(MINSDL_MAJOR) \
    "." XSTRING(MINSDL_MINOR) "." XSTRING(MINSDL_PATCH)

    if (ver < SDL_VERSIONNUM(MINSDL_MAJOR, MINSDL_MINOR, MINSDL_PATCH)) {
        Sys_Dialog(DT_ERROR, va("SDL version " MINSDL_VERSION " or greater is required, "
                                "but only version %d.%d.%d was found. You may be able to obtain a more recent copy "
                                "from http://www.libsdl.org/.",
                                SDL_VERSIONNUM_MAJOR(ver), SDL_VERSIONNUM_MINOR(ver), SDL_VERSIONNUM_MICRO(ver)),
                   "SDL Library Too Old");

        Sys_Exit(1);
    }

    Sys_PlatformInit();

    Sys_Milliseconds();
    Sys_Microseconds();

#ifdef __APPLE__
    if (argc >= 2 && Q_strncmp(argv[1], "-psn", 4) == 0)
        argc = 1;

    Sys_DisableStateRestoration();
#endif

    Sys_ParseArgs(argc, argv);

    {
        static char path[MAX_OSPATH];
        const char* name = argv[0];
        const char* p;

        for (p = argv[0]; *p; p++) {
            if (*p == '/' || *p == '\\')
                name = p + 1;
        }
        Q_strncpyz(binaryName, name, sizeof(binaryName));
        if (Sys_PathAbsolute(argv[0])) {
            Q_strncpyz(path, argv[0], sizeof(path));
        } else {
            Com_sprintf(path, sizeof(path), "%s%c%s", Sys_Cwd(), PATH_SEP, argv[0]);
        }
        Sys_SetBinaryPath(Sys_Dirname(path));
    }
    Sys_SetDefaultInstallPath(Sys_LayoutRoot(DEFAULT_BASEDIR));

    for (i = 1; i < argc; i++) {
        commandLineSize += (int)strlen(argv[i]) + 3;
    }
    commandLine = calloc((size_t)commandLineSize, 1);
    if (!commandLine) {
        Sys_Error("Out of memory for the command line");
    }

    for (i = 1; i < argc; i++) {
        qboolean containsSpaces;

        if (!strcmp(argv[i], "--uri")) {
#ifdef PROTOCOL_HANDLER
            if (argc > i + 1) {
                protocolCommand = Sys_ParseProtocolUri(argv[i + 1]);
            }
#endif
            break;
        }

        containsSpaces = strchr(argv[i], ' ') != NULL;
        if (containsSpaces)
            Q_strcat(commandLine, commandLineSize, "\"");

        Q_strcat(commandLine, commandLineSize, argv[i]);

        if (containsSpaces)
            Q_strcat(commandLine, commandLineSize, "\"");

        Q_strcat(commandLine, commandLineSize, " ");
    }

#ifdef PROTOCOL_HANDLER
    if (protocolCommand != NULL) {
        Q_strcat(commandLine, commandLineSize, "+");
        Q_strcat(commandLine, commandLineSize, protocolCommand);
        free(protocolCommand);
    }
#endif

    CON_Init();
    Com_Init(commandLine);
    NET_Init();

    signal(SIGILL, Sys_SigHandler);
    signal(SIGFPE, Sys_SigHandler);
    signal(SIGSEGV, Sys_SigHandler);
    signal(SIGTERM, Sys_QuitSignalHandler);
    signal(SIGINT, Sys_QuitSignalHandler);

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop(Com_Frame, 0, 1);
#else
    while (1) {
        if (sys_quitSignal) {
            char command[64];

            Com_sprintf(command, sizeof(command), "quit Received signal %d\n", (int)sys_quitSignal);
            Cbuf_ExecuteText(EXEC_NOW, command);
        }
        Com_Frame();
    }
#endif

    return 0;
}
