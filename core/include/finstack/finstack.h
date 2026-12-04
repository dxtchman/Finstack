/*
 * finstack.h: the Finstack core's C interface.
 *
 * Every platform reaches the C++ core through these few functions: Kotlin on Android (JNI), Swift on iPhone,
 * Mac and Apple TV, C++ on Windows and Linux, JavaScript on the web (WebAssembly).
 *
 * The interface is deliberately small. Almost everything is one call, fs_core_call(), which takes a command
 * name and its parameters as JSON and returns a JSON reply:
 *
 *     {"ok": true,  "result": ...}
 *     {"ok": false, "error": {"code": "auth", "message": "Wrong username or password", "status": 401}}
 *
 * Commands are listed in docs/core-commands.md. Fast paths that must not go through JSON (audio buffers, video
 * frames) get their own functions as they arrive.
 *
 * The host supplies the things that belong to the platform: HTTP on phones and the web (so the system's
 * certificates, proxies and network rules apply), a secret store for sign-in tokens (Android Keystore, Apple
 * Keychain, ...), and where log lines go.
 *
 * Threads: fs_core_call() may be called from any thread, and from several at once. Calls that reach a server
 * block until it answers, so hosts call them off the UI thread. Set the HTTP transport and secret store once,
 * right after fs_core_create(), before the first call.
 *
 * Strings are UTF-8. Every char* the core returns is freed with fs_string_free().
 */
#ifndef FINSTACK_H
#define FINSTACK_H

#include <stddef.h>

#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#define FS_API EMSCRIPTEN_KEEPALIVE
#elif defined(_WIN32) && defined(FINSTACK_SHARED_BUILD)
#define FS_API __declspec(dllexport)
#elif defined(_WIN32)
#define FS_API
#else
#define FS_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* The core's version, e.g. "0.1.0". Static: do not free. */
FS_API const char* fs_version(void);

/* Frees any string the core returned. NULL is fine. */
FS_API void fs_string_free(char* s);

/* ---------------------------------------------------------------- logging */

enum { FS_LOG_DEBUG = 0, FS_LOG_INFO = 1, FS_LOG_WARN = 2, FS_LOG_ERROR = 3 };

/* Where log lines go (Logcat, os_log, a file...). Without one they go to stderr. Global for the process. */
typedef void (*fs_log_fn)(void* user, int level, const char* tag, const char* message);
FS_API void fs_set_log_sink(fs_log_fn fn, void* user);
FS_API void fs_set_log_level(int min_level);

/* ---------------------------------------------------------------- the core */

typedef struct fs_core fs_core;

/*
 * Creates a core. config_json:
 *
 *   {
 *     "dataDir":       "/data/user/0/com.andy.finstack/files",  required: where the database lives;
 *                                                               ":memory:" keeps everything in memory
 *     "platform":      "android",                               android, ios, macos, windows, linux, web
 *     "deviceName":    "Galaxy S25 Ultra",                      shown on servers' device lists
 *     "deviceId":      "...",                                   optional: generated once and kept otherwise
 *     "clientName":    "Finstack",                              optional
 *     "clientVersion": "0.1.0"                                  optional: the app's own version
 *   }
 *
 * Returns NULL on failure and, if error_out is not NULL, a message to free with fs_string_free().
 */
FS_API fs_core* fs_core_create(const char* config_json, char** error_out);
FS_API void fs_core_destroy(fs_core* core);

/* Runs one command. params_json may be NULL or "" for none. Never returns NULL. */
FS_API char* fs_core_call(fs_core* core, const char* method, const char* params_json);

/* ---------------------------------------------------------------- HTTP from the host */

typedef struct fs_http_request {
    const char* method;    /* "GET", "POST", ... */
    const char* url;       /* absolute */
    const char* headers;   /* "Name: value" lines joined by "\n" */
    const char* body;      /* may be NULL */
    size_t body_len;
    int timeout_ms;
} fs_http_request;

typedef struct fs_http_reply fs_http_reply;

/*
 * Performs one request, synchronously, and reports the outcome on reply with exactly one of the two functions
 * below before returning. Called on the thread that called fs_core_call().
 */
typedef void (*fs_http_fn)(void* user, const fs_http_request* request, fs_http_reply* reply);

/* The server answered (any status). headers: "Name: value" lines joined by "\n". The core copies everything. */
FS_API void fs_http_reply_set(fs_http_reply* reply, int status, const char* headers, const char* body,
                              size_t body_len);
/* No answer: DNS, connection, TLS or timeout failure. */
FS_API void fs_http_reply_fail(fs_http_reply* reply, const char* error);

/* Replaces the built-in HTTP client (or supplies one where there is none, such as on phones). */
FS_API void fs_core_set_http(fs_core* core, fs_http_fn fn, void* user);

/* ---------------------------------------------------------------- secrets from the host */

typedef struct fs_secret_reply fs_secret_reply;

/* Answers a get: call once with the value, or not at all when there is none. The core copies it. */
FS_API void fs_secret_reply_set(fs_secret_reply* reply, const char* value);

typedef struct fs_secret_store {
    void* user;
    void (*get)(void* user, const char* key, fs_secret_reply* reply);
    void (*put)(void* user, const char* key, const char* value);
    void (*remove)(void* user, const char* key);
} fs_secret_store;

/*
 * Where sign-in tokens are kept. The core copies the struct. Without one, tokens go in the core's own database:
 * fine for development tools, not for apps.
 */
FS_API void fs_core_set_secrets(fs_core* core, const fs_secret_store* store);

#ifdef __cplusplus
}
#endif

#endif /* FINSTACK_H */
