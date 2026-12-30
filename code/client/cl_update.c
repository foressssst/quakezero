#include "client.h"
#include "../qcommon/json.h"
#include "../qcommon/unzip.h"
#include "tweetnacl.h"

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#ifdef _MSC_VER
#pragma comment(lib, "winhttp.lib")
#endif
#else
#include <dlfcn.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define CL_UPDATE_URL "https://gist.githubusercontent.com/foressssst/65861cb796e4d984cfd73b384e8c2098/raw/quakezero-version.txt"
#define CL_UPDATE_API "https://api.github.com/repos/foressssst/quakezero/releases/latest"
#define CL_UPDATE_BETA_API "https://api.github.com/repos/foressssst/quakezero/releases?per_page=1"
#define CL_UPDATE_RECHECK_MS 3600000
#define CL_UPDATE_RELEASE_TAG "https://github.com/foressssst/quakezero/releases/tag/"
#define CL_UPDATE_DOWNLOAD "https://github.com/foressssst/quakezero/releases/download/"
#define CL_UPDATE_TIMEOUT_MS 5000
#define CL_CLUB_SITE "https://quakeclub.com"
#define CL_SITE_IMAGE_MAX 0x100000
#define CL_CLUB_IDENTITY "/api/qz/identidad?steamIds="
#define CL_CLUB_IMAGES "/api/qz/imagen/"
#define CL_CLUB_MAX 256
#define CL_CLUB_BATCH 32
#define CL_CLUB_WAIT 4000
#define CL_CLUB_TRIES 4
#define CL_CLUB_RETRY 1000
#define CL_CLUB_RETRY_FAILED 30000
#define CL_CLUB_IMAGE_MAX 0x40000
#define CL_UPDATE_DOWNLOAD_TIMEOUT_MS 30000
#define CL_VERIFIED_URL "https://gist.githubusercontent.com/foressssst/65861cb796e4d984cfd73b384e8c2098/raw/quakezero-verified.txt"
#define CL_VERIFIED_MAX 64
#define CL_VERIFIED_TEXT 8192
#define CL_UPDATE_ZIP "quakezero-update.zip"
#define CL_UPDATE_STAGE "quakezero-update"
#define CL_UPDATE_MAX_FILES 64

#if defined(_WIN32) && defined(_M_ARM64)
#define CL_UPDATE_ASSET "quakezero-windows-arm64.zip"
#elif defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#define CL_UPDATE_ASSET "quakezero-windows-x64.zip"
#elif defined(__linux__) && defined(__aarch64__)
#define CL_UPDATE_ASSET "quakezero-linux-arm64.zip"
#elif defined(__linux__) && defined(__x86_64__)
#define CL_UPDATE_ASSET "quakezero-linux-x86_64.zip"
#endif

enum { CLU_IDLE, CLU_RUNNING, CLU_DONE, CLU_FAILED, CLU_HANDLED };
enum { CLD_IDLE, CLD_RUNNING, CLD_DOWNLOADED, CLD_EXTRACT, CLD_READY, CLD_FAILED };

#define CL_UPDATE_SITE "https://github.com/"
#define CL_VIDEO_SITE "https://pub-ad23407a3c15497799842a38688c8ab4.r2.dev/videos/"
#define CL_UPDATE_FILES "https://pub-ad23407a3c15497799842a38688c8ab4.r2.dev/v%s/files.txt"
#define CL_UPDATE_FILES_SIGNED "quakezero files v%s\n"
#define CL_UPDATE_FILES_TEXT 8192

static char clUpdateText[0x40000];
static char clUpdateURL[512];
static char clUpdateNotes[8192];
static char clUpdateName[32];

enum { CLC_NEW, CLC_ASKED, CLC_READY, CLC_FAILED };

typedef struct {
    uint64_t steamId;
    volatile long state;
    int asked;
    char flag[MAX_QPATH];
    qhandle_t flagShader;
} clClub_t;

static clClub_t clClub[CL_CLUB_MAX];
static int clClubCount;
static int clClubNext;
static int clClubAsk[CL_CLUB_BATCH];
static int clClubAskCount;
static volatile long clClubBusy;
static char clClubDir[MAX_OSPATH];
static char clClubText[8192];
static byte clClubImage[CL_CLUB_IMAGE_MAX];
static volatile long clUpdateState;
static cvar_t* cl_checkUpdates;
static qboolean clUpdateBeta;
static int clUpdateCheckedAt;
static int clUpdateNoticeServer = -1;

static char clUpdateAsset[512];
static char clUpdateDigest[72];
static long clUpdateAssetSize;
static volatile long clDownloadState;
static volatile long clDownloadBytes;
static char clUpdateDir[MAX_OSPATH];
static char clUpdateZipPath[MAX_OSPATH];
static char clUpdateExe[MAX_OSPATH];
static char clUpdateFiles[CL_UPDATE_MAX_FILES][MAX_QPATH];
static int clUpdateNumFiles;
static int clUpdateShownPercent = -1;
static qboolean clUpdateRestart;
static qboolean clUpdateAutoRestart;
static volatile long clVerifiedState;
static char clVerifiedText[CL_VERIFIED_TEXT];
static unsigned char clVerifiedSigned[CL_VERIFIED_TEXT + crypto_sign_BYTES];
static unsigned char clVerifiedOpened[CL_VERIFIED_TEXT + crypto_sign_BYTES];
static byte clVerifiedIP[CL_VERIFIED_MAX][4];
static unsigned short clVerifiedPort[CL_VERIFIED_MAX];
static int clVerifiedCount;
static const unsigned char clVerifiedKey[crypto_sign_PUBLICKEYBYTES] = {
    0x54, 0x31, 0x1a, 0xf6, 0xdd, 0x5a, 0x2e, 0xe0, 0xc5, 0x43, 0xd5, 0xd5, 0xa8, 0x8b, 0x11, 0x25,
    0xf1, 0xb7, 0x96, 0xdc, 0xbf, 0xd9, 0xe8, 0xaf, 0x59, 0xe8, 0x44, 0xd2, 0x92, 0xba, 0x05, 0x89,
};

static void CL_UpdateSet(volatile long* v, long state) {
#ifdef _MSC_VER
    InterlockedExchange(v, state);
#else
    __atomic_store_n(v, state, __ATOMIC_RELEASE);
#endif
}

static long CL_UpdateGet(volatile long* v) {
#ifdef _MSC_VER
    return InterlockedCompareExchange(v, 0, 0);
#else
    return __atomic_load_n(v, __ATOMIC_ACQUIRE);
#endif
}

typedef struct {
    unsigned int h[8];
    unsigned long long bits;
    byte block[64];
    int used;
} clSha256_t;

static const unsigned int clSha256K[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};

#define CL_ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void CL_Sha256Init(clSha256_t* s) {
    static const unsigned int init[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

    Com_Memcpy(s->h, init, sizeof(init));
    s->bits = 0;
    s->used = 0;
}

static void CL_Sha256Block(clSha256_t* s, const byte* p) {
    unsigned int w[64], v[8], t1, t2;
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = ((unsigned int)p[i * 4] << 24) | ((unsigned int)p[i * 4 + 1] << 16) | ((unsigned int)p[i * 4 + 2] << 8) |
               (unsigned int)p[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        w[i] = w[i - 16] + (CL_ROR(w[i - 15], 7) ^ CL_ROR(w[i - 15], 18) ^ (w[i - 15] >> 3)) + w[i - 7] +
               (CL_ROR(w[i - 2], 17) ^ CL_ROR(w[i - 2], 19) ^ (w[i - 2] >> 10));
    }
    Com_Memcpy(v, s->h, sizeof(v));
    for (i = 0; i < 64; i++) {
        t1 = v[7] + (CL_ROR(v[4], 6) ^ CL_ROR(v[4], 11) ^ CL_ROR(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) +
             clSha256K[i] + w[i];
        t2 = (CL_ROR(v[0], 2) ^ CL_ROR(v[0], 13) ^ CL_ROR(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        v[7] = v[6];
        v[6] = v[5];
        v[5] = v[4];
        v[4] = v[3] + t1;
        v[3] = v[2];
        v[2] = v[1];
        v[1] = v[0];
        v[0] = t1 + t2;
    }
    for (i = 0; i < 8; i++) {
        s->h[i] += v[i];
    }
}

static void CL_Sha256Update(clSha256_t* s, const void* data, int len) {
    const byte* p = (const byte*)data;

    s->bits += (unsigned long long)len * 8;
    while (len > 0) {
        int n = 64 - s->used < len ? 64 - s->used : len;

        Com_Memcpy(s->block + s->used, p, n);
        s->used += n;
        p += n;
        len -= n;
        if (s->used == 64) {
            CL_Sha256Block(s, s->block);
            s->used = 0;
        }
    }
}

static void CL_Sha256Hex(clSha256_t* s, char* out) {
    unsigned long long bits = s->bits;
    byte pad = 0x80;
    byte len[8];
    int i;

    CL_Sha256Update(s, &pad, 1);
    pad = 0;
    while (s->used != 56) {
        CL_Sha256Update(s, &pad, 1);
    }
    for (i = 0; i < 8; i++) {
        len[i] = (byte)(bits >> (56 - i * 8));
    }
    CL_Sha256Update(s, len, 8);
    for (i = 0; i < 8; i++) {
        Com_sprintf(out + i * 8, 9, "%08x", s->h[i]);
    }
}

typedef struct {
    char* buf;
    int size;
    int used;
    FILE* file;
    clSha256_t* sha;
    volatile long* bytes;
    qboolean failed;
} clUpdateSink_t;

static void CL_UpdateSinkWrite(clUpdateSink_t* sink, const char* data, int n) {
    int room;

    if (sink->file) {
        if (fwrite(data, 1, (size_t)n, sink->file) != (size_t)n) {
            sink->failed = qtrue;
        }
        CL_Sha256Update(sink->sha, data, n);
        CL_UpdateSet(sink->bytes, CL_UpdateGet(sink->bytes) + n);
        return;
    }
    room = sink->size - 1 - sink->used;
    if (n > room) {
        n = room;
    }
    Com_Memcpy(sink->buf + sink->used, data, n);
    sink->used += n;
}

#ifdef _WIN32
static qboolean CL_UpdateHttpGet(const char* address, clUpdateSink_t* sink, int timeout) {
    URL_COMPONENTS uc;
    wchar_t url[512], host[256], path[512];
    HINTERNET session = NULL, connect = NULL, request = NULL;
    DWORD status = 0, statusLen = sizeof(status), got = 0;
    char chunk[16384];
    qboolean ok = qfalse;

    if (!MultiByteToWideChar(CP_UTF8, 0, address, -1, url, ARRAY_LEN(url))) {
        return qfalse;
    }
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.lpszHostName = host;
    uc.dwHostNameLength = ARRAY_LEN(host);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = ARRAY_LEN(path);
    if (!WinHttpCrackUrl(url, 0, 0, &uc) || uc.nScheme != INTERNET_SCHEME_HTTPS) {
        return qfalse;
    }
    session = WinHttpOpen(L"quakezero", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                          WINHTTP_NO_PROXY_BYPASS, 0);
    if (session) {
        WinHttpSetTimeouts(session, timeout, timeout, timeout, timeout);
        connect = WinHttpConnect(session, host, uc.nPort, 0);
    }
    if (connect) {
        request = WinHttpOpenRequest(connect, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                     WINHTTP_FLAG_SECURE);
    }
    if (request && WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(request, NULL) &&
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                            &status, &statusLen, WINHTTP_NO_HEADER_INDEX) &&
        status == 200) {
        ok = qtrue;
        while (WinHttpReadData(request, chunk, sizeof(chunk), &got) && got > 0) {
            CL_UpdateSinkWrite(sink, chunk, (int)got);
        }
    }
    if (request) {
        WinHttpCloseHandle(request);
    }
    if (connect) {
        WinHttpCloseHandle(connect);
    }
    if (session) {
        WinHttpCloseHandle(session);
    }
    return ok;
}
#else
#define CLU_CURLOPT_WRITEDATA 10001
#define CLU_CURLOPT_URL 10002
#define CLU_CURLOPT_TIMEOUT 13
#define CLU_CURLOPT_USERAGENT 10018
#define CLU_CURLOPT_WRITEFUNCTION 20011
#define CLU_CURLOPT_FOLLOWLOCATION 52
#define CLU_CURLOPT_CONNECTTIMEOUT 78
#define CLU_CURLOPT_NOSIGNAL 99
#define CLU_CURLOPT_LOW_SPEED_LIMIT 19
#define CLU_CURLOPT_LOW_SPEED_TIME 20
#define CLU_CURLOPT_REDIR_PROTOCOLS 182
#define CLU_CURLOPT_REDIR_PROTOCOLS_STR 10319
#define CLU_CURLPROTO_HTTPS 2L
#define CLU_CURLINFO_RESPONSE_CODE 0x200002

#define CLU_CURL_GLOBAL_DEFAULT 3L

static size_t CL_UpdateWrite(char* data, size_t size, size_t count, void* user) {
    CL_UpdateSinkWrite((clUpdateSink_t*)user, data, (int)(size * count));
    return size * count;
}

static struct {
    void* (*easyInit)(void);
    int (*easySetopt)(void*, int, ...);
    int (*easyPerform)(void*);
    int (*easyGetinfo)(void*, int, ...);
    void (*easyCleanup)(void*);
    qboolean ready;
} clCurl;

static pthread_once_t clCurlOnce = PTHREAD_ONCE_INIT;

static void CL_UpdateCurlLoad(void) {
    static const char* const names[] = {"libcurl.so.4", "libcurl.so", "libcurl.4.dylib", "/usr/lib/libcurl.4.dylib",
                                        "libcurl.dylib"};
    int (*globalInit)(long);
    void* lib = NULL;
    int i;

    for (i = 0; i < (int)ARRAY_LEN(names) && !lib; i++) {
        lib = dlopen(names[i], RTLD_NOW);
    }
    if (!lib) {
        return;
    }
    *(void**)&globalInit = dlsym(lib, "curl_global_init");
    *(void**)&clCurl.easyInit = dlsym(lib, "curl_easy_init");
    *(void**)&clCurl.easySetopt = dlsym(lib, "curl_easy_setopt");
    *(void**)&clCurl.easyPerform = dlsym(lib, "curl_easy_perform");
    *(void**)&clCurl.easyGetinfo = dlsym(lib, "curl_easy_getinfo");
    *(void**)&clCurl.easyCleanup = dlsym(lib, "curl_easy_cleanup");
    if (!globalInit || !clCurl.easyInit || !clCurl.easySetopt || !clCurl.easyPerform || !clCurl.easyGetinfo ||
        !clCurl.easyCleanup || globalInit(CLU_CURL_GLOBAL_DEFAULT) != 0) {
        return;
    }
    clCurl.ready = qtrue;
}

static void CL_UpdateCurlInit(void) {
    pthread_once(&clCurlOnce, CL_UpdateCurlLoad);
}

static qboolean CL_UpdateHttpGet(const char* address, clUpdateSink_t* sink, int timeout) {
    void* (*easyInit)(void);
    int (*easySetopt)(void*, int, ...);
    int (*easyPerform)(void*);
    int (*easyGetinfo)(void*, int, ...);
    void (*easyCleanup)(void*);
    void* curl;
    long code = 0;
    qboolean ok = qfalse;

    if (Q_strncmp(address, "https://", 8)) {
        return qfalse;
    }
    CL_UpdateCurlInit();
    if (!clCurl.ready) {
        return qfalse;
    }
    easyInit = clCurl.easyInit;
    easySetopt = clCurl.easySetopt;
    easyPerform = clCurl.easyPerform;
    easyGetinfo = clCurl.easyGetinfo;
    easyCleanup = clCurl.easyCleanup;
    if ((curl = easyInit()) != NULL) {
        easySetopt(curl, CLU_CURLOPT_URL, address);
        easySetopt(curl, CLU_CURLOPT_WRITEFUNCTION, CL_UpdateWrite);
        easySetopt(curl, CLU_CURLOPT_WRITEDATA, sink);
        if (sink->file) {
            easySetopt(curl, CLU_CURLOPT_LOW_SPEED_LIMIT, 1L);
            easySetopt(curl, CLU_CURLOPT_LOW_SPEED_TIME, (long)(timeout / 1000));
        } else {
            easySetopt(curl, CLU_CURLOPT_TIMEOUT, (long)(timeout / 1000));
        }
        easySetopt(curl, CLU_CURLOPT_CONNECTTIMEOUT, (long)(CL_UPDATE_TIMEOUT_MS / 1000));
        easySetopt(curl, CLU_CURLOPT_FOLLOWLOCATION, 1L);
        easySetopt(curl, CLU_CURLOPT_REDIR_PROTOCOLS_STR, "https");
        easySetopt(curl, CLU_CURLOPT_REDIR_PROTOCOLS, CLU_CURLPROTO_HTTPS);
        easySetopt(curl, CLU_CURLOPT_NOSIGNAL, 1L);
        easySetopt(curl, CLU_CURLOPT_USERAGENT, "quakezero");
        if (easyPerform(curl) == 0 && easyGetinfo(curl, CLU_CURLINFO_RESPONSE_CODE, &code) == 0 && code == 200) {
            ok = qtrue;
        }
        easyCleanup(curl);
    }
    return ok;
}
#endif

static qboolean CL_UpdateFetch(const char* address, char* out, int size) {
    clUpdateSink_t sink;

    Com_Memset(&sink, 0, sizeof(sink));
    sink.buf = out;
    sink.size = size;
    out[0] = '\0';
    if (!CL_UpdateHttpGet(address, &sink, CL_UPDATE_TIMEOUT_MS) || sink.used <= 0) {
        return qfalse;
    }
    out[sink.used] = '\0';
    return qtrue;
}

static const char* CL_UpdateJsonValue(const char* text, const char* key) {
    const char* p = strstr(text, key);

    if (!p) {
        return NULL;
    }
    p += strlen(key);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':') {
        p++;
    }
    return p;
}

static void CL_UpdateFindAsset(const char* text) {
#ifdef CL_UPDATE_ASSET
    const char* end = text + strlen(text);
    const char* release = JSON_ArrayGetFirstValue(text, end);
    const char* assets = release ? JSON_ObjectGetNamedValue(release, end, "assets") : NULL;
    const char* asset;
    const char* v;
    char name[64];

    for (asset = assets ? JSON_ArrayGetFirstValue(assets, end) : NULL; asset;
         asset = JSON_ArrayGetNextValue(asset, end)) {
        v = JSON_ObjectGetNamedValue(asset, end, "name");
        if (!v || !JSON_ValueGetString(v, end, name, sizeof(name)) || Q_stricmp(name, CL_UPDATE_ASSET)) {
            continue;
        }
        v = JSON_ObjectGetNamedValue(asset, end, "browser_download_url");
        if (v) {
            JSON_ValueGetString(v, end, clUpdateAsset, sizeof(clUpdateAsset));
        }
        v = JSON_ObjectGetNamedValue(asset, end, "digest");
        if (v) {
            JSON_ValueGetString(v, end, clUpdateDigest, sizeof(clUpdateDigest));
        }
        v = JSON_ObjectGetNamedValue(asset, end, "size");
        clUpdateAssetSize = v ? (long)JSON_ValueGetDouble(v, end) : 0;
        if (Q_strncmp(clUpdateAsset, CL_UPDATE_DOWNLOAD, (int)sizeof(CL_UPDATE_DOWNLOAD) - 1) ||
            Q_strncmp(clUpdateDigest, "sha256:", 7) || strlen(clUpdateDigest) != 71 || clUpdateAssetSize <= 0) {
            clUpdateAsset[0] = '\0';
        }
        return;
    }
#else
    (void)text;
#endif
}

static int CL_UpdateHex4(const char* p, const char* end) {
    int v = 0;
    int i;

    if (end - p < 4) {
        return -1;
    }
    for (i = 0; i < 4; i++) {
        int c = (unsigned char)p[i];

        v <<= 4;
        if (c >= '0' && c <= '9') {
            v |= c - '0';
        } else if (c >= 'a' && c <= 'f') {
            v |= c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            v |= c - 'A' + 10;
        } else {
            return -1;
        }
    }
    return v;
}

static void CL_UpdateJsonText(const char* p, const char* end, char* out, int size) {
    int n = 0;

    out[0] = '\0';
    if (!p || p >= end || *p != '"') {
        return;
    }
    for (p++; p < end && *p != '"' && n < size - 4; p++) {
        int c = (unsigned char)*p;
        int cp;

        if (c != '\\') {
            if (c >= 0x20) {
                out[n++] = (char)c;
            }
            continue;
        }
        if (++p >= end) {
            break;
        }
        switch (*p) {
            case 'n':
                out[n++] = '\n';
                break;
            case 't':
                out[n++] = ' ';
                break;
            case 'r':
            case 'b':
            case 'f':
                break;
            case 'u':
                cp = CL_UpdateHex4(p + 1, end);
                if (cp < 0) {
                    break;
                }
                p += 4;
                if (cp < 0x20 || (cp >= 0xd800 && cp <= 0xdfff)) {
                    break;
                }
                if (cp < 0x80) {
                    out[n++] = (char)cp;
                } else if (cp < 0x800) {
                    out[n++] = (char)(0xc0 | (cp >> 6));
                    out[n++] = (char)(0x80 | (cp & 0x3f));
                } else {
                    out[n++] = (char)(0xe0 | (cp >> 12));
                    out[n++] = (char)(0x80 | ((cp >> 6) & 0x3f));
                    out[n++] = (char)(0x80 | (cp & 0x3f));
                }
                break;
            default:
                out[n++] = *p;
                break;
        }
    }
    if (p < end && *p != '"') {
        while (n > 0 && ((unsigned char)out[n - 1] & 0xc0) == 0x80) {
            n--;
        }
        if (n > 0 && (unsigned char)out[n - 1] >= 0xc0) {
            n--;
        }
    }
    out[n] = '\0';
}

static void CL_UpdateFindNotes(const char* text) {
    const char* end = text + strlen(text);
    const char* release = JSON_ArrayGetFirstValue(text, end);

    CL_UpdateJsonText(release ? JSON_ObjectGetNamedValue(release, end, "body") : NULL, end, clUpdateNotes,
                      sizeof(clUpdateNotes));
}

int CL_UpdateNotes(char* buf, int size) {
    if (size <= 0) {
        return 0;
    }
    buf[0] = '\0';
    if (!clUpdateURL[0] || !clUpdateNotes[0] || CL_UpdateGet(&clUpdateState) == CLU_RUNNING) {
        return 0;
    }
    Q_strncpyz(buf, clUpdateNotes, size);
    return (int)strlen(buf);
}

static int CL_SiteImageKind(const byte* d, int n, int* w, int* h) {
    int i = 2;

    if (n >= 24 && !memcmp(d, "\x89PNG\r\n\x1a\n", 8)) {
        *w = (d[16] << 24) | (d[17] << 16) | (d[18] << 8) | d[19];
        *h = (d[20] << 24) | (d[21] << 16) | (d[22] << 8) | d[23];
        return 2;
    }
    if (n < 4 || d[0] != 0xff || d[1] != 0xd8) {
        return 0;
    }
    while (i + 9 < n) {
        int m = d[i + 1];

        if (d[i] != 0xff) {
            return 0;
        }
        if (m == 0xff) {
            i++;
        } else if (m == 0x01 || (m >= 0xd0 && m <= 0xd8)) {
            i += 2;
        } else if (m >= 0xc0 && m <= 0xcf && m != 0xc4 && m != 0xc8 && m != 0xcc) {
            *h = (d[i + 5] << 8) | d[i + 6];
            *w = (d[i + 7] << 8) | d[i + 8];
            return 1;
        } else {
            i += 2 + ((d[i + 2] << 8) | d[i + 3]);
        }
    }
    return 0;
}

static qboolean CL_SiteImage(const char* url, const char* prefix, const char* dir, const char* folder, byte* buf,
                             int bufSize, char* pic, int size, int* w, int* h) {
    static const char* const ext[2] = {"jpg", "png"};
    char address[512];
    char path[MAX_OSPATH];
    char tmp[MAX_OSPATH];
    char hex[65];
    clUpdateSink_t sink;
    clSha256_t sha;
    const char* c;
    FILE* f;
    int n = 0, kind = 0, i;

    pic[0] = '\0';
    *w = *h = 0;
    if (!dir[0] || Q_strncmp(url, prefix, (int)strlen(prefix)) || strlen(url) > 200 || strstr(url, "..")) {
        return qfalse;
    }
    for (c = url; *c; c++) {
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '-' ||
              *c == '_' || *c == '/' || *c == '.')) {
            return qfalse;
        }
    }
    CL_Sha256Init(&sha);
    CL_Sha256Update(&sha, url, (int)strlen(url));
    CL_Sha256Hex(&sha, hex);
    hex[16] = '\0';
    for (i = 0; i < 2 && !kind; i++) {
        Com_sprintf(path, sizeof(path), "%s%c%s.%s", dir, PATH_SEP, hex, ext[i]);
        f = Sys_FOpen(path, "rb");
        if (f) {
            n = (int)fread(buf, 1, (size_t)bufSize, f);
            fclose(f);
            if (n > 0 && CL_SiteImageKind(buf, n, w, h) == i + 1) {
                kind = i + 1;
            }
        }
    }
    if (!kind) {
        Com_Memset(&sink, 0, sizeof(sink));
        sink.buf = (char*)buf;
        sink.size = bufSize;
        Com_sprintf(address, sizeof(address), "%s%s", CL_CLUB_SITE, url);
        if (!CL_UpdateHttpGet(address, &sink, CL_UPDATE_TIMEOUT_MS) || sink.used <= 0 || sink.used >= sink.size - 1) {
            return qfalse;
        }
        n = sink.used;
        kind = CL_SiteImageKind(buf, n, w, h);
        if (!kind) {
            return qfalse;
        }
        Com_sprintf(path, sizeof(path), "%s%c%s.%s", dir, PATH_SEP, hex, ext[kind - 1]);
        Com_sprintf(tmp, sizeof(tmp), "%s.tmp", path);
        f = Sys_FOpen(tmp, "wb");
        if (!f) {
            return qfalse;
        }
        i = fwrite(buf, 1, (size_t)n, f) == (size_t)n;
        fclose(f);
        if (!i || rename(tmp, path)) {
            remove(tmp);
            return qfalse;
        }
    }
    if (*w <= 0 || *h <= 0 || *w > 8192 || *h > 8192) {
        return qfalse;
    }
    Com_sprintf(pic, size, "%s/%s.%s", folder, hex, ext[kind - 1]);
    return qtrue;
}

static void CL_SiteImageDir(char* dir, int size, const char* name) {
    const char* base = Sys_DefaultCachePath();

    dir[0] = '\0';
    if (!base || !base[0]) {
        return;
    }
    Com_sprintf(dir, size, "%s%c%s%cx", base, PATH_SEP, name, PATH_SEP);
    FS_CreatePath(dir);
    dir[strlen(dir) - 2] = '\0';
}

static int CL_VerifiedHex(char c);

static const unsigned char clUpdateFilesKeys[][crypto_sign_PUBLICKEYBYTES] = {
    {0x9e, 0x9f, 0x17, 0x89, 0x55, 0xe8, 0xb7, 0xca, 0x27, 0xa0, 0xf1, 0xde, 0x14, 0x1f, 0x93, 0x44,
     0x12, 0x82, 0x12, 0x83, 0x8a, 0x58, 0xb6, 0xdc, 0x92, 0xd3, 0xd4, 0x79, 0xb1, 0xd6, 0x05, 0x0a},
    {0x88, 0x0b, 0x45, 0x2f, 0xa5, 0x42, 0x35, 0x1a, 0x20, 0xce, 0xc5, 0x51, 0x85, 0xff, 0x25, 0x33,
     0xa0, 0x4c, 0xd9, 0xd9, 0x1c, 0x36, 0xa1, 0xf4, 0x6b, 0x8d, 0xac, 0x79, 0x3c, 0xff, 0x7e, 0x32},
};

static qboolean CL_UpdateSignedAsset(const char* version) {
#ifdef CL_UPDATE_ASSET
    static char files[CL_UPDATE_FILES_TEXT];
    static unsigned char signedText[crypto_sign_BYTES + CL_UPDATE_FILES_TEXT + 64];
    static unsigned char opened[crypto_sign_BYTES + CL_UPDATE_FILES_TEXT + 64];
    char sig[256], head[64], url[256], hash[65];
    const char* line;
    unsigned long long openedLen;
    int i, hi, lo, headLen, len, n;
    long size;
    qboolean ok = qfalse;

    Com_sprintf(url, sizeof(url), CL_UPDATE_FILES, version);
    if (!CL_UpdateFetch(url, files, sizeof(files))) {
        return qfalse;
    }
    Q_strcat(url, sizeof(url), ".sig");
    if (!CL_UpdateFetch(url, sig, sizeof(sig)) || strlen(sig) < crypto_sign_BYTES * 2) {
        return qfalse;
    }
    for (i = 0; i < crypto_sign_BYTES; i++) {
        hi = CL_VerifiedHex(sig[i * 2]);
        lo = CL_VerifiedHex(sig[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return qfalse;
        }
        signedText[i] = (unsigned char)(hi << 4 | lo);
    }
    for (i = crypto_sign_BYTES * 2; sig[i]; i++) {
        if (!isspace((unsigned char)sig[i])) {
            return qfalse;
        }
    }
    headLen = Com_sprintf(head, sizeof(head), CL_UPDATE_FILES_SIGNED, version);
    len = (int)strlen(files);
    if (headLen <= 0 || headLen + len > CL_UPDATE_FILES_TEXT + 63) {
        return qfalse;
    }
    Com_Memcpy(signedText + crypto_sign_BYTES, head, headLen);
    Com_Memcpy(signedText + crypto_sign_BYTES + headLen, files, len);
    for (i = 0; i < (int)ARRAY_LEN(clUpdateFilesKeys) && !ok; i++) {
        ok = crypto_sign_open(opened, &openedLen, signedText,
                              (unsigned long long)(crypto_sign_BYTES + headLen + len), clUpdateFilesKeys[i]) == 0;
    }
    if (!ok) {
        return qfalse;
    }
    n = (int)strlen(CL_UPDATE_ASSET);
    for (line = files; line && *line; line = strchr(line, '\n')) {
        if (*line == '\n') {
            line++;
        }
        if (Q_strncmp(line, CL_UPDATE_ASSET, n) || line[n] != ' ') {
            continue;
        }
        if (sscanf(line + n + 1, "%ld %64s", &size, hash) != 2) {
            return qfalse;
        }
        return size == clUpdateAssetSize && strlen(hash) == 64 && !Q_stricmp(hash, clUpdateDigest + 7);
    }
#else
    (void)version;
#endif
    return qfalse;
}

static void CL_UpdateFindName(const char* tag) {
    const char* p = CL_UpdateJsonValue(tag, "\"name\"");
    int n;

    if (!p || *p++ != '"') {
        return;
    }
    for (n = 0; p[n] && p[n] != '"'; n++) {
        if (n >= (int)sizeof(clUpdateName) - 1 || (!Q_isalpha(p[n]) && (p[n] < '0' || p[n] > '9') && p[n] != '.' && p[n] != '-' && p[n] != ' ')) {
            clUpdateName[0] = '\0';
            return;
        }
        clUpdateName[n] = p[n];
        clUpdateName[n + 1] = '\0';
    }
}

static qboolean CL_UpdateFromGitHub(void) {
    char tag[32];
    const char* p;
    int n;

    clUpdateName[0] = '\0';
    if (!CL_UpdateFetch(clUpdateBeta ? CL_UPDATE_BETA_API : CL_UPDATE_API, clUpdateText, sizeof(clUpdateText))) {
        return qfalse;
    }
    p = CL_UpdateJsonValue(clUpdateText, "\"tag_name\"");
    if (!p || *p++ != '"') {
        return qfalse;
    }
    for (n = 0; n < (int)sizeof(tag) - 1 && p[n] && p[n] != '"'; n++) {
        if ((p[n] < '0' || p[n] > '9') && p[n] != '.' && p[n] != 'v' && !(clUpdateBeta && (p[n] == '-' || (p[n] >= 'a' && p[n] <= 'z')))) {
            return qfalse;
        }
        tag[n] = p[n];
    }
    if (p[n] != '"' || !n) {
        return qfalse;
    }
    tag[n] = '\0';
    CL_UpdateFindName(p);
    CL_UpdateFindAsset(clUpdateText);
    CL_UpdateFindNotes(clUpdateText);
    if (clUpdateAsset[0] && !CL_UpdateSignedAsset(tag[0] == 'v' ? tag + 1 : tag)) {
        Com_DPrintf("update: %s is not in the signed file list, opening the release page instead\n", tag);
        clUpdateAsset[0] = '\0';
    }
    Com_sprintf(clUpdateText, sizeof(clUpdateText), "%s %s%s", tag[0] == 'v' ? tag + 1 : tag,
                CL_UPDATE_RELEASE_TAG, tag);
    return qtrue;
}

void randombytes(unsigned char* out, unsigned long long len) {
    while (len > 0) {
        int n = len > 1024 ? 1024 : (int)len;

        Com_RandomBytes(out, n);
        out += n;
        len -= (unsigned long long)n;
    }
}

static int CL_VerifiedHex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static qboolean CL_VerifiedLoad(void) {
    const char* body;
    const char* line;
    unsigned long long opened;
    unsigned int a, b, c, d, port;
    int i, hi, lo, len;

    if (!CL_UpdateFetch(CL_VERIFIED_URL, clVerifiedText, sizeof(clVerifiedText))) {
        return qfalse;
    }
    body = strchr(clVerifiedText, '\n');
    if (!body || body - clVerifiedText != crypto_sign_BYTES * 2) {
        return qfalse;
    }
    for (i = 0; i < crypto_sign_BYTES; i++) {
        hi = CL_VerifiedHex(clVerifiedText[i * 2]);
        lo = CL_VerifiedHex(clVerifiedText[i * 2 + 1]);
        if (hi < 0 || lo < 0) {
            return qfalse;
        }
        clVerifiedSigned[i] = (unsigned char)(hi << 4 | lo);
    }
    body++;
    len = (int)strlen(body);
    Com_Memcpy(clVerifiedSigned + crypto_sign_BYTES, body, len);
    if (crypto_sign_open(clVerifiedOpened, &opened, clVerifiedSigned, (unsigned long long)(crypto_sign_BYTES + len),
                         clVerifiedKey) != 0) {
        return qfalse;
    }
    for (line = body; line && *line && clVerifiedCount < CL_VERIFIED_MAX; line = strchr(line, '\n')) {
        if (*line == '\n') {
            line++;
        }
        if (sscanf(line, "%u.%u.%u.%u:%u", &a, &b, &c, &d, &port) == 5 && a < 256 && b < 256 && c < 256 && d < 256 &&
            port > 0 && port < 65536) {
            clVerifiedIP[clVerifiedCount][0] = (byte)a;
            clVerifiedIP[clVerifiedCount][1] = (byte)b;
            clVerifiedIP[clVerifiedCount][2] = (byte)c;
            clVerifiedIP[clVerifiedCount][3] = (byte)d;
            clVerifiedPort[clVerifiedCount] = (unsigned short)port;
            clVerifiedCount++;
        }
    }
    return qtrue;
}

qboolean CL_ServerVerified(const netadr_t* adr) {
    int i;

    if (adr->type != NA_IP || CL_UpdateGet(&clVerifiedState) != CLU_DONE) {
        return qfalse;
    }
    for (i = 0; i < clVerifiedCount; i++) {
        if (!memcmp(adr->ip, clVerifiedIP[i], 4) && (unsigned short)BigShort(adr->port) == clVerifiedPort[i]) {
            return qtrue;
        }
    }
    return qfalse;
}

qboolean CL_ClubActive(void) {
    return (qboolean)(clClubDir[0] && clc.state >= CA_CONNECTED && !clc.demoplaying &&
                      CL_ServerVerified(&clc.serverAddress));
}

static qboolean CL_ClubImage(const char* url, char* pic, int size, int* w, int* h) {
    int i;

    if (Q_strncmp(url, CL_CLUB_IMAGES, (int)strlen(CL_CLUB_IMAGES))) {
        return qfalse;
    }
    for (i = 0; i < CL_CLUB_TRIES; i++) {
        if (i) {
            Sys_Sleep(CL_CLUB_RETRY);
        }
        if (CL_SiteImage(url, CL_CLUB_IMAGES, clClubDir, "club", clClubImage, sizeof(clClubImage), pic, size, w, h)) {
            return qtrue;
        }
    }
    return qfalse;
}

static void CL_ClubThread(void* unused) {
    char address[1024];
    char pic[MAX_QPATH];
    char id[24];
    char avatar[256];
    char flag[256];
    const char* line;
    const char* next;
    clClub_t* c;
    uint64_t steamId;
    qboolean ok;
    int i, n, w, h;

    (void)unused;
    n = Com_sprintf(address, sizeof(address), "%s%s", CL_CLUB_SITE, CL_CLUB_IDENTITY);
    for (i = 0; i < clClubAskCount; i++) {
        n += Com_sprintf(address + n, sizeof(address) - n, "%s%llu", i ? "," : "",
                         (unsigned long long)clClub[clClubAsk[i]].steamId);
    }
    ok = qfalse;
    for (i = 0; i < CL_CLUB_TRIES && !ok; i++) {
        if (i) {
            Sys_Sleep(CL_CLUB_RETRY);
        }
        ok = CL_UpdateFetch(address, clClubText, sizeof(clClubText));
    }
    for (line = clClubText; ok && *line; line = next) {
        next = strchr(line, '\n');
        next = next ? next + 1 : line + strlen(line);
        if (sscanf(line, "%23s %255s %255s", id, avatar, flag) != 3) {
            continue;
        }
        steamId = strtoull(id, NULL, 10);
        for (i = 0; i < clClubAskCount; i++) {
            c = &clClub[clClubAsk[i]];
            if (c->steamId != steamId) {
                continue;
            }
            if (!strcmp(flag, "-")) {
                CL_UpdateSet(&c->state, CLC_READY);
            } else if (CL_ClubImage(flag, pic, sizeof(pic), &w, &h) && w > 0 && h > 0) {
                Q_strncpyz(c->flag, pic, sizeof(c->flag));
                CL_UpdateSet(&c->state, CLC_READY);
            } else {
                CL_UpdateSet(&c->state, CLC_FAILED);
            }
        }
    }
    for (i = 0; i < clClubAskCount; i++) {
        c = &clClub[clClubAsk[i]];
        if (CL_UpdateGet(&c->state) == CLC_ASKED) {
            CL_UpdateSet(&c->state, ok ? CLC_READY : CLC_FAILED);
        }
    }
    CL_UpdateSet(&clClubBusy, 0);
}

static clClub_t* CL_ClubFind(uint64_t steamId) {
    int i;

    for (i = 0; steamId && i < clClubCount; i++) {
        if (clClub[i].steamId == steamId) {
            return &clClub[i];
        }
    }
    return NULL;
}

static clClub_t* CL_ClubEntry(uint64_t steamId) {
    clClub_t* c = CL_ClubFind(steamId);

    if (c || !steamId) {
        return c;
    }
    if (clClubCount < CL_CLUB_MAX) {
        c = &clClub[clClubCount++];
    } else if (!CL_UpdateGet(&clClubBusy)) {
        c = &clClub[clClubNext];
        clClubNext = (clClubNext + 1) % CL_CLUB_MAX;
    } else {
        return NULL;
    }
    Com_Memset(c, 0, sizeof(*c));
    c->steamId = steamId;
    return c;
}

static qhandle_t CL_ClubShader(const char* pic, qhandle_t* shader) {
    if (!*shader) {
        *shader = pic[0] ? re.RegisterShaderNoMip(pic) : 0;
        if (!*shader) {
            *shader = -1;
        }
    }
    return *shader > 0 ? *shader : 0;
}

qhandle_t CL_ClubKnownFlag(uint64_t steamId) {
    clClub_t* c = CL_ClubFind(steamId);

    if (!c || CL_UpdateGet(&c->state) != CLC_READY) {
        return 0;
    }
    return CL_ClubShader(c->flag, &c->flagShader);
}

qhandle_t CL_ClubFlag(uint64_t steamId) {
    if (!CL_ClubActive() || !CL_ClubEntry(steamId)) {
        return 0;
    }
    return CL_ClubKnownFlag(steamId);
}

void CL_ClubClearShaders(void) {
    int i;

    for (i = 0; i < clClubCount; i++) {
        clClub[i].flagShader = 0;
    }
}

static void CL_ClubFrame(void) {
    int i;

    if (CL_UpdateGet(&clClubBusy) || !CL_ClubActive()) {
        return;
    }
    clClubAskCount = 0;
    for (i = 0; i < clClubCount && clClubAskCount < CL_CLUB_BATCH; i++) {
        long st = CL_UpdateGet(&clClub[i].state);

        if (st == CLC_NEW || (st == CLC_FAILED && cls.realtime - clClub[i].asked > CL_CLUB_RETRY_FAILED)) {
            CL_UpdateSet(&clClub[i].state, CLC_ASKED);
            clClub[i].asked = cls.realtime ? cls.realtime : 1;
            clClubAsk[clClubAskCount++] = i;
        }
    }
    if (!clClubAskCount) {
        return;
    }
    CL_UpdateSet(&clClubBusy, 1);
    if (!Sys_ThreadCreate(CL_ClubThread, NULL)) {
        for (i = 0; i < clClubAskCount; i++) {
            CL_UpdateSet(&clClub[clClubAsk[i]].state, CLC_FAILED);
        }
        CL_UpdateSet(&clClubBusy, 0);
    }
}

static void CL_UpdateRecheckThread(void* unused) {
    (void)unused;
    CL_UpdateSet(&clUpdateState, CL_UpdateFromGitHub() ? CLU_DONE : CLU_FAILED);
}

static qboolean CL_UpdateBetaChannel(void) {
    static const char* const names[] = {"launcher.toml", "launcher.cfg"};
    char* text;
    const char* line;
    qboolean beta = qfalse;
    int i;

    for (i = 0; i < (int)ARRAY_LEN(names); i++) {
        if (FS_ReadFile(names[i], (void**)&text) <= 0 || !text) {
            continue;
        }
        for (line = text; line && *line; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL) {
            while (*line == ' ' || *line == '\t') {
                line++;
            }
            if (!Q_strncmp(line, "channel", 7)) {
                const char* end = strchr(line, '\n');
                int len = end ? (int)(end - line) : (int)strlen(line);
                char buf[64];

                Q_strncpyz(buf, line, len + 1 < (int)sizeof(buf) ? len + 1 : (int)sizeof(buf));
                beta = strstr(buf, "beta") != NULL;
            }
        }
        FS_FreeFile(text);
        return beta;
    }
    return qfalse;
}

static qboolean CL_UpdateVersionOk(const char* s) {
    if (*s < '0' || *s > '9') {
        return qfalse;
    }
    while ((*s >= '0' && *s <= '9') || *s == '.') {
        s++;
    }
    if (!*s) {
        return qtrue;
    }
    if (Q_strncmp(s, "-preview-", 9) || s[9] < '0' || s[9] > '9') {
        return qfalse;
    }
    for (s += 9; *s >= '0' && *s <= '9'; s++) {
    }
    return *s == '\0';
}

static void CL_UpdateNotice(void) {
    char version[32];

    if (clc.state != CA_ACTIVE || clc.demoplaying || !cgvm || cl.serverId == clUpdateNoticeServer ||
        Q_stricmp(Cvar_VariableString("cl_updateStatus"), "available")) {
        return;
    }
    clUpdateNoticeServer = cl.serverId;
    Q_strncpyz(version, Cvar_VariableString("cl_updateName"), sizeof(version));
    Cmd_TokenizeString(va("updatenotice \"^5UPDATE:^7 %s %s is now available. Close the game to update through the launcher.\"",
                          strstr(version, "-preview-") ? "Experimental build" : "Quake Zero", version));
    CL_GameCommand();
}

static void CL_UpdateRecheck(void) {
    if (!cl_checkUpdates->integer || CL_UpdateGet(&clUpdateState) != CLU_HANDLED ||
        CL_UpdateGet(&clDownloadState) != CLD_IDLE || cls.realtime - clUpdateCheckedAt < CL_UPDATE_RECHECK_MS) {
        return;
    }
    clUpdateCheckedAt = cls.realtime;
    clUpdateBeta = CL_UpdateBetaChannel();
    CL_UpdateSet(&clUpdateState, CLU_RUNNING);
    if (!Sys_ThreadCreate(CL_UpdateRecheckThread, NULL)) {
        CL_UpdateSet(&clUpdateState, CLU_HANDLED);
    }
}

static void CL_UpdateThread(void* unused) {
    (void)unused;
    if (CL_UpdateGet(&clUpdateState) == CLU_RUNNING) {
        if (CL_UpdateFromGitHub()) {
            CL_UpdateSet(&clUpdateState, CLU_DONE);
        } else {
            CL_UpdateSet(&clUpdateState,
                         CL_UpdateFetch(CL_UPDATE_URL, clUpdateText, sizeof(clUpdateText)) ? CLU_DONE : CLU_FAILED);
        }
    }
    CL_UpdateSet(&clVerifiedState, CL_VerifiedLoad() ? CLU_DONE : CLU_FAILED);
}

static void CL_UpdateParts(const char* s, int parts[4]) {
    int i;

    parts[0] = parts[1] = parts[2] = 0;
    parts[3] = INT_MAX;
    for (i = 0; i < 3 && *s >= '0' && *s <= '9'; i++) {
        parts[i] = atoi(s);
        while (*s >= '0' && *s <= '9') {
            s++;
        }
        if (*s == '.' && i < 2) {
            s++;
        }
    }
    if (i && !Q_strncmp(s, "-preview-", 9)) {
        parts[3] = atoi(s + 9);
    } else if (i && !Q_strncmp(s, "-beta-", 6)) {
        parts[3] = atoi(s + 6) - INT_MAX;
    }
}

static int CL_UpdateCompare(const char* a, const char* b) {
    int x[4], y[4];
    int i;

    CL_UpdateParts(a, x);
    CL_UpdateParts(b, y);
    for (i = 0; i < 4; i++) {
        if (x[i] != y[i]) {
            return x[i] < y[i] ? -1 : 1;
        }
    }
    return 0;
}

static const char* CL_UpdatePath(const char* name) {
    return va("%s%c%s", clUpdateDir, PATH_SEP, name);
}

static void CL_UpdateDownloadThread(void* unused) {
    clUpdateSink_t sink;
    clSha256_t sha;
    char hex[65];
    qboolean ok;

    (void)unused;
    Com_Memset(&sink, 0, sizeof(sink));
    CL_Sha256Init(&sha);
    sink.sha = &sha;
    sink.bytes = &clDownloadBytes;
    sink.file = Sys_FOpen(clUpdateZipPath, "wb");
    if (!sink.file) {
        CL_UpdateSet(&clDownloadState, CLD_FAILED);
        return;
    }
    ok = CL_UpdateHttpGet(clUpdateAsset, &sink, CL_UPDATE_DOWNLOAD_TIMEOUT_MS);
    fclose(sink.file);
    CL_Sha256Hex(&sha, hex);
    if (!ok || sink.failed || CL_UpdateGet(&clDownloadBytes) != clUpdateAssetSize || Q_stricmp(hex, clUpdateDigest + 7)) {
        remove(clUpdateZipPath);
        CL_UpdateSet(&clDownloadState, CLD_FAILED);
        return;
    }
    CL_UpdateSet(&clDownloadState, CLD_DOWNLOADED);
}

static qboolean CL_UpdateSafeName(const char* name) {
    const char* p;

    if (!name[0] || name[0] == '/' || name[0] == '\\' || strchr(name, ':') || strstr(name, "..") ||
        strlen(name) >= MAX_QPATH - 8) {
        return qfalse;
    }
    for (p = name; *p; p++) {
        if ((unsigned char)*p < ' ' || *p == '\\') {
            return qfalse;
        }
    }
    return qtrue;
}

static void CL_UpdateMakeDirs(const char* path) {
    char dir[MAX_OSPATH];
    char* p;

    Q_strncpyz(dir, path, sizeof(dir));
    for (p = dir + strlen(clUpdateDir) + 1; *p; p++) {
        if (*p == '/' || *p == '\\') {
            *p = '\0';
            Sys_Mkdir(dir);
            *p = PATH_SEP;
        }
    }
}

static qboolean CL_UpdateExtract(void) {
    static byte buf[65536];
    unz_file_info info;
    char name[MAX_QPATH];
    unzFile zip;
    FILE* out;
    char path[MAX_OSPATH];
    int ret, n;
    qboolean ok = qtrue;

    clUpdateNumFiles = 0;
    zip = unzOpen(clUpdateZipPath);
    if (!zip) {
        return qfalse;
    }
    Sys_Mkdir(CL_UpdatePath(CL_UPDATE_STAGE));
    for (ret = unzGoToFirstFile(zip); ok && ret == UNZ_OK; ret = unzGoToNextFile(zip)) {
        if (unzGetCurrentFileInfo(zip, &info, name, sizeof(name), NULL, 0, NULL, 0) != UNZ_OK) {
            ok = qfalse;
            break;
        }
        if (name[0] && name[strlen(name) - 1] == '/') {
            continue;
        }
        if (!CL_UpdateSafeName(name) || clUpdateNumFiles >= CL_UPDATE_MAX_FILES) {
            ok = qfalse;
            break;
        }
        CL_UpdateMakeDirs(CL_UpdatePath(va("%s/%s", CL_UPDATE_STAGE, name)));
        Q_strncpyz(path, CL_UpdatePath(va("%s%c%s", CL_UPDATE_STAGE, PATH_SEP, name)), sizeof(path));
        out = Sys_FOpen(path, "wb");
        if (!out || unzOpenCurrentFile(zip) != UNZ_OK) {
            if (out) {
                fclose(out);
            }
            ok = qfalse;
            break;
        }
        while ((n = unzReadCurrentFile(zip, buf, sizeof(buf))) > 0) {
            if (fwrite(buf, 1, (size_t)n, out) != (size_t)n) {
                ok = qfalse;
                break;
            }
        }
        if (n < 0 || unzCloseCurrentFile(zip) != UNZ_OK) {
            ok = qfalse;
        }
        fclose(out);
#ifndef _WIN32
        if ((info.external_fa >> 16) & 0111) {
            chmod(path, (mode_t)((info.external_fa >> 16) & 0777));
        }
#endif
        Q_strncpyz(clUpdateFiles[clUpdateNumFiles++], name, MAX_QPATH);
    }
    unzClose(zip);
    remove(clUpdateZipPath);
    return (qboolean)(ok && clUpdateNumFiles > 0);
}

static qboolean CL_UpdateMove(const char* from, const char* to) {
#ifdef _WIN32
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING) ? qtrue : qfalse;
#else
    return rename(from, to) == 0 ? qtrue : qfalse;
#endif
}

static void CL_UpdateCleanup(void) {
    static const char* const dirs[] = {"", "baseqz"};
    char dir[MAX_OSPATH];
    char** list;
    int i, j, count;

    for (i = 0; i < (int)ARRAY_LEN(dirs); i++) {
        if (dirs[i][0]) {
            Com_sprintf(dir, sizeof(dir), "%s%c%s", clUpdateDir, PATH_SEP, dirs[i]);
        } else {
            Q_strncpyz(dir, clUpdateDir, sizeof(dir));
        }
        list = Sys_ListFiles(dir, ".old", NULL, &count, qfalse);
        for (j = 0; list && j < count; j++) {
            remove(va("%s%c%s", dir, PATH_SEP, list[j]));
        }
        Sys_FreeFileList(list);
    }
    remove(clUpdateZipPath);
}

static void CL_UpdateExeDir(void) {
    char* slash;
#ifdef _WIN32
    DWORD n = GetModuleFileNameA(NULL, clUpdateDir, sizeof(clUpdateDir));

    if (!n || n >= sizeof(clUpdateDir)) {
        clUpdateDir[0] = '\0';
    }
#else
    ssize_t n = readlink("/proc/self/exe", clUpdateDir, sizeof(clUpdateDir) - 1);

    clUpdateDir[n > 0 ? n : 0] = '\0';
#endif
    Q_strncpyz(clUpdateExe, clUpdateDir, sizeof(clUpdateExe));
    slash = strrchr(clUpdateDir, PATH_SEP);
    if (slash) {
        *slash = '\0';
    } else {
        clUpdateDir[0] = '\0';
    }
}

static qboolean CL_UpdateByLauncher(void) {
    if (CL_UpdateGet(&clDownloadState) != CLD_IDLE || Q_stricmp(Cvar_VariableString("cl_updateStatus"), "available") ||
        !Sys_OpenLauncher()) {
        return qfalse;
    }
    Cbuf_ExecuteText(EXEC_APPEND, "quit\n");
    return qtrue;
}

static void CL_OpenUpdate_f(void) {
    if (!CL_UpdateByLauncher() && clUpdateURL[0]) {
        CL_OpenURL(clUpdateURL);
    }
}

static void CL_UpdateDownload_f(void) {
    long state = CL_UpdateGet(&clDownloadState);

    if (CL_UpdateGet(&clUpdateState) == CLU_RUNNING) {
        return;
    }
    if (!clUpdateAsset[0] || !clUpdateDir[0] || state == CLD_FAILED) {
        CL_OpenUpdate_f();
        return;
    }
    if (state != CLD_IDLE || CL_UpdateByLauncher()) {
        return;
    }
    clUpdateAutoRestart = qtrue;
    CL_UpdateSet(&clDownloadBytes, 0);
    CL_UpdateSet(&clDownloadState, CLD_RUNNING);
    Cvar_Set("cl_updateStatus", "downloading");
    Cvar_Set("cl_updateProgress", "0");
    if (!Sys_ThreadCreate(CL_UpdateDownloadThread, NULL)) {
        CL_UpdateSet(&clDownloadState, CLD_FAILED);
    }
}

static const struct {
    const char* name;
    long size;
    const char* sha256;
} clVideos[] = {
    {"rocket.mp4", 9673397, "782dd3be4cb8dac82bcfb0a6b0b2570e147fce616d45f885b2539cc4e758f8b9"},
    {"strafe.mp4", 10167637, "8a46ea39256c72f9f165c219e897203998163895cc270fb8de0b293ea1e4ec5a"},
};

static volatile long clVideoState;
static volatile long clVideoBytes;
static long clVideoSize;
static char clVideoSha[65];
static char clVideoURL[256];
static char clVideoPath[MAX_OSPATH];
static char clVideoTemp[MAX_OSPATH];
static int clVideoShown;

static void CL_VideoThread(void* unused) {
    clUpdateSink_t sink;
    clSha256_t sha;
    char hex[65];
    qboolean ok;

    (void)unused;
    Com_Memset(&sink, 0, sizeof(sink));
    CL_Sha256Init(&sha);
    sink.sha = &sha;
    sink.bytes = &clVideoBytes;
    sink.file = Sys_FOpen(clVideoTemp, "wb");
    if (!sink.file) {
        CL_UpdateSet(&clVideoState, CLD_FAILED);
        return;
    }
    ok = CL_UpdateHttpGet(clVideoURL, &sink, CL_UPDATE_DOWNLOAD_TIMEOUT_MS);
    fclose(sink.file);
    CL_Sha256Hex(&sha, hex);
    if (!ok || sink.failed || CL_UpdateGet(&clVideoBytes) != clVideoSize || Q_stricmp(hex, clVideoSha)) {
        remove(clVideoTemp);
        CL_UpdateSet(&clVideoState, CLD_FAILED);
        return;
    }
    remove(clVideoPath);
    if (rename(clVideoTemp, clVideoPath)) {
        remove(clVideoTemp);
        CL_UpdateSet(&clVideoState, CLD_FAILED);
        return;
    }
    CL_UpdateSet(&clVideoState, CLD_DOWNLOADED);
}

static void CL_VideoFetch_f(void) {
    const char* name = Cmd_Argv(1);
    FILE* f;
    long size = -1;
    int i;

    if (CL_UpdateGet(&clVideoState) == CLD_RUNNING) {
        return;
    }
    for (i = 0; i < (int)ARRAY_LEN(clVideos) && Q_stricmp(name, clVideos[i].name); i++) {
    }
    if (i == (int)ARRAY_LEN(clVideos)) {
        Cvar_Set("cl_videoProgress", "-1");
        return;
    }
    Q_strncpyz(clVideoPath, FS_BuildOSPath(Cvar_VariableString("fs_homepath"), NULL, va("video/%s", clVideos[i].name)),
               sizeof(clVideoPath));
    f = Sys_FOpen(clVideoPath, "rb");
    if (f) {
        if (!fseek(f, 0, SEEK_END)) {
            size = ftell(f);
        }
        fclose(f);
    }
    if (size == clVideos[i].size) {
        Cvar_Set("cl_videoProgress", "100");
        return;
    }
    FS_CreatePath(clVideoPath);
    Com_sprintf(clVideoTemp, sizeof(clVideoTemp), "%s.tmp", clVideoPath);
    Com_sprintf(clVideoURL, sizeof(clVideoURL), "%s%s", CL_VIDEO_SITE, clVideos[i].name);
    Q_strncpyz(clVideoSha, clVideos[i].sha256, sizeof(clVideoSha));
    clVideoSize = clVideos[i].size;
    clVideoShown = 0;
    CL_UpdateSet(&clVideoBytes, 0);
    CL_UpdateSet(&clVideoState, CLD_RUNNING);
    Cvar_Set("cl_videoProgress", "0");
    if (!Sys_ThreadCreate(CL_VideoThread, NULL)) {
        CL_UpdateSet(&clVideoState, CLD_FAILED);
    }
}

static void CL_VideoFetchFrame(void) {
    long state = CL_UpdateGet(&clVideoState);
    int percent;

    if (state == CLD_RUNNING) {
        percent = clVideoSize > 0 ? (int)(CL_UpdateGet(&clVideoBytes) * 100.0 / clVideoSize) : 0;
        percent = percent > 99 ? 99 : percent;
        if (percent != clVideoShown) {
            clVideoShown = percent;
            Cvar_Set("cl_videoProgress", va("%i", percent));
        }
    } else if (state == CLD_DOWNLOADED) {
        CL_UpdateSet(&clVideoState, CLD_IDLE);
        Cvar_Set("cl_videoProgress", "100");
    } else if (state == CLD_FAILED) {
        CL_UpdateSet(&clVideoState, CLD_IDLE);
        Cvar_Set("cl_videoProgress", "-1");
    }
}

static void CL_UpdateRestart_f(void) {
    if (CL_UpdateGet(&clDownloadState) != CLD_READY) {
        return;
    }
    clUpdateRestart = qtrue;
    Cbuf_ExecuteText(EXEC_APPEND, "quit\n");
}

void CL_UpdateApplyOnExit(void) {
    char target[MAX_OSPATH], staged[MAX_OSPATH], old[MAX_OSPATH];
    int i;

    if (CL_UpdateGet(&clDownloadState) != CLD_READY) {
        return;
    }
    for (i = 0; i < clUpdateNumFiles; i++) {
        Q_strncpyz(target, CL_UpdatePath(clUpdateFiles[i]), sizeof(target));
        Q_strncpyz(staged, CL_UpdatePath(va("%s%c%s", CL_UPDATE_STAGE, PATH_SEP, clUpdateFiles[i])), sizeof(staged));
        Com_sprintf(old, sizeof(old), "%s.old", target);
        remove(old);
        CL_UpdateMakeDirs(target);
        CL_UpdateMove(target, old);
        if (!CL_UpdateMove(staged, target)) {
            CL_UpdateMove(old, target);
        }
    }
#ifdef _WIN32
    RemoveDirectoryA(CL_UpdatePath(va("%s%cbaseqz", CL_UPDATE_STAGE, PATH_SEP)));
    RemoveDirectoryA(CL_UpdatePath(CL_UPDATE_STAGE));
    if (clUpdateRestart && !Sys_OpenLauncher()) {
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        static char line[8192];

        Q_strncpyz(line, GetCommandLineA(), sizeof(line));
        Com_Memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        if (CreateProcessA(clUpdateExe, line, NULL, NULL, FALSE, 0, NULL, clUpdateDir, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
#else
    rmdir(CL_UpdatePath(va("%s%cbaseqz", CL_UPDATE_STAGE, PATH_SEP)));
    rmdir(CL_UpdatePath(CL_UPDATE_STAGE));
    if (clUpdateRestart && !Sys_OpenLauncher()) {
        char* args[2];

        args[0] = clUpdateExe;
        args[1] = NULL;
        if (chdir(clUpdateDir) == 0) {
            execv(clUpdateExe, args);
        }
    }
#endif
}

void CL_UpdateInit(void) {
#ifndef _WIN32
    CL_UpdateCurlInit();
#endif
    cl_checkUpdates = Cvar_Get("cl_checkUpdates", "1", CVAR_ARCHIVE | CVAR_USERSAVE);
    Cvar_Get("cl_updateVersion", "", CVAR_ROM);
    Cvar_Get("cl_updateName", "", CVAR_ROM);
    Cvar_Get("cl_updateStatus", "", CVAR_ROM);
    Cvar_Get("cl_updateProgress", "0", CVAR_ROM);
    Cvar_Get("cl_updateAuto", "0", CVAR_ROM);
    Cvar_Get("cl_videoProgress", "0", CVAR_ROM);
    Cmd_AddCommand("openupdate", CL_OpenUpdate_f);
    Cmd_AddCommand("updatedownload", CL_UpdateDownload_f);
    Cmd_AddCommand("updaterestart", CL_UpdateRestart_f);
    Cmd_AddCommand("videofetch", CL_VideoFetch_f);
    if (!clUpdateDir[0]) {
        CL_UpdateExeDir();
        if (clUpdateDir[0]) {
            Q_strncpyz(clUpdateZipPath, CL_UpdatePath(CL_UPDATE_ZIP), sizeof(clUpdateZipPath));
            CL_UpdateCleanup();
        }
    }
    if (!clClubDir[0]) {
        CL_SiteImageDir(clClubDir, sizeof(clClubDir), "club");
    }
    if (CL_UpdateGet(&clVerifiedState) != CLU_IDLE) {
        return;
    }
    CL_UpdateSet(&clVerifiedState, CLU_RUNNING);
    if (cl_checkUpdates->integer && CL_UpdateGet(&clUpdateState) == CLU_IDLE) {
        clUpdateBeta = CL_UpdateBetaChannel();
        clUpdateCheckedAt = cls.realtime;
        CL_UpdateSet(&clUpdateState, CLU_RUNNING);
    }
    if (!Sys_ThreadCreate(CL_UpdateThread, NULL)) {
        if (CL_UpdateGet(&clUpdateState) == CLU_RUNNING) {
            CL_UpdateSet(&clUpdateState, CLU_FAILED);
        }
        CL_UpdateSet(&clVerifiedState, CLU_FAILED);
    }
}

static void CL_UpdateDownloadFrame(void) {
    long state = CL_UpdateGet(&clDownloadState);
    int percent;

    if (state == CLD_RUNNING) {
        percent = clUpdateAssetSize > 0 ? (int)(CL_UpdateGet(&clDownloadBytes) * 100.0 / clUpdateAssetSize) : 0;
        if (percent != clUpdateShownPercent) {
            clUpdateShownPercent = percent;
            Cvar_Set("cl_updateProgress", va("%i", percent > 100 ? 100 : percent));
        }
    } else if (state == CLD_DOWNLOADED) {
        Cvar_Set("cl_updateProgress", "100");
        Cvar_Set("cl_updateStatus", "installing");
        CL_UpdateSet(&clDownloadState, CLD_EXTRACT);
    } else if (state == CLD_EXTRACT) {
        if (CL_UpdateExtract()) {
            CL_UpdateSet(&clDownloadState, CLD_READY);
            Cvar_Set("cl_updateStatus", "ready");
            Com_Printf("The Quake Zero update is ready; it is installed when the game restarts.\n");
        } else {
            CL_UpdateSet(&clDownloadState, CLD_FAILED);
            Cvar_Set("cl_updateStatus", "failed");
        }
    } else if (state == CLD_READY) {
        if (clUpdateAutoRestart && !clUpdateRestart && clc.state == CA_DISCONNECTED) {
            CL_UpdateRestart_f();
        }
    } else if (state == CLD_FAILED && Q_stricmp(Cvar_VariableString("cl_updateStatus"), "failed")) {
        Cvar_Set("cl_updateStatus", "failed");
        Com_Printf("The Quake Zero update could not be downloaded.\n");
    }
}

void CL_UpdateFrame(void) {
    char version[32];
    char url[512];
    long state;

    CL_UpdateDownloadFrame();
    CL_VideoFetchFrame();
    CL_ClubFrame();
    CL_UpdateNotice();
    CL_UpdateRecheck();
    state = CL_UpdateGet(&clUpdateState);
    if (state != CLU_DONE && state != CLU_FAILED) {
        return;
    }
    CL_UpdateSet(&clUpdateState, CLU_HANDLED);
    clUpdateCheckedAt = cls.realtime;
    if (state == CLU_FAILED) {
        Com_DPrintf("update check: no answer\n");
        return;
    }
    if (sscanf(clUpdateText, "%31s %511s", version, url) < 2) {
        return;
    }
    if (!CL_UpdateVersionOk(version)) {
        return;
    }
    if (Q_strncmp(url, CL_UPDATE_SITE, (int)sizeof(CL_UPDATE_SITE) - 1)) {
        return;
    }
    if (CL_UpdateCompare(version, PRODUCT_VERSION) <= 0) {
        Cvar_Set("cl_updateVersion", PRODUCT_VERSION_SHOWN);
        Cvar_Set("cl_updateName", PRODUCT_VERSION_SHOWN);
        Cvar_Set("cl_updateStatus", "latest");
        Com_Printf("Quake Zero is up to date (%s)\n", PRODUCT_VERSION_SHOWN);
        return;
    }
    if (Q_stricmp(Cvar_VariableString("cl_updateVersion"), version)) {
        clUpdateNoticeServer = -1;
    }
    Q_strncpyz(clUpdateURL, url, sizeof(clUpdateURL));
    Cvar_Set("cl_updateVersion", version);
    Cvar_Set("cl_updateName", clUpdateName[0] ? clUpdateName : version);
    Cvar_Set("cl_updateStatus", "available");
    Cvar_Set("cl_updateAuto", clUpdateAsset[0] && clUpdateDir[0] ? "1" : "0");
    Com_Printf("A new version of Quake Zero is available: %s\n%s\n", Cvar_VariableString("cl_updateName"), url);
}
