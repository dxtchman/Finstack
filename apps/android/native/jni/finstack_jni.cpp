// The JNI layer between the Android app and the Finstack core (finstack.h).
//
// Every string crosses as a UTF-8 byte array, never through NewStringUTF/GetStringUTFChars: those use Java's
// "modified UTF-8", which mangles emoji and other characters outside the basic plane (library and server names
// can hold them).
//
// The core calls back into Kotlin for HTTP (HttpBridge) and for the token store (SecretBridge), on the thread
// that called FinstackNative.call(). The players read media through StreamBridge, remote control opens its
// WebSockets through SocketBridge, and the core reports events through EventBridge, from threads of their own:
// those are attached to the JVM on first use and detached when they end (a thread that ends while attached aborts
// the app).
#include <jni.h>
#include <pthread.h>

#include <android/log.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#include "finstack/finstack.h"

#if defined(__ANDROID__) && defined(FINSTACK_HAS_MPV)
// libavcodec (libavcodec/jni.h): FFmpeg's hardware decoders (MediaCodec) and mpv's Android sound output reach
// Java through this VM.
extern "C" int av_jni_set_java_vm(void* vm, void* log_ctx);
#endif

namespace {

JavaVM* g_vm = nullptr;

jclass g_httpResultClass = nullptr;
jmethodID g_httpExecute = nullptr;
jfieldID g_resultStatus = nullptr;
jfieldID g_resultHeaders = nullptr;
jfieldID g_resultBody = nullptr;
jfieldID g_resultError = nullptr;

jmethodID g_secretGet = nullptr;
jmethodID g_secretPut = nullptr;
jmethodID g_secretRemove = nullptr;

jmethodID g_streamOpen = nullptr;
jfieldID g_streamResultStatus = nullptr;
jfieldID g_streamResultHeaders = nullptr;
jfieldID g_streamResultError = nullptr;
jfieldID g_streamResultRead = nullptr;
jfieldID g_streamReadBuffer = nullptr;
jmethodID g_streamReadRead = nullptr;
jmethodID g_streamReadCancel = nullptr;
jmethodID g_streamReadClose = nullptr;

jmethodID g_eventOnEvent = nullptr;

jmethodID g_socketOpen = nullptr;
jmethodID g_socketSend = nullptr;
jmethodID g_socketClose = nullptr;

struct Context {
    fs_core* core = nullptr;
    jobject http = nullptr;     // global ref to an HttpBridge
    jobject secrets = nullptr;  // global ref to a SecretBridge
    jobject streams = nullptr;  // global ref to a StreamBridge
    jobject sockets = nullptr;  // global ref to a SocketBridge
    jobject events = nullptr;   // global ref to an EventBridge
    jobject videoSurface = nullptr;  // global ref to the Surface video draws on
};

// Threads the core started (players, decoders) get attached to the JVM the first time they call into Kotlin.
// This key's destructor detaches them as they end.
pthread_key_t g_detachKey;
pthread_once_t g_detachOnce = PTHREAD_ONCE_INIT;

void detachThread(void*) {
    if (g_vm) g_vm->DetachCurrentThread();
}

void makeDetachKey() { pthread_key_create(&g_detachKey, detachThread); }

JNIEnv* currentEnv() {
    JNIEnv* env = nullptr;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) return env;
#ifdef __ANDROID__
    const jint attached = g_vm->AttachCurrentThread(&env, nullptr);  // Android's jni.h takes JNIEnv**
#else
    const jint attached = g_vm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr);  // the JDK's: void**
#endif
    if (attached != JNI_OK) return nullptr;
    pthread_once(&g_detachOnce, makeDetachKey);
    pthread_setspecific(g_detachKey, reinterpret_cast<void*>(1));  // any non-null value makes the destructor run
    return env;
}

std::string bytesToString(JNIEnv* env, jbyteArray bytes) {
    if (!bytes) return {};
    const jsize n = env->GetArrayLength(bytes);
    std::string s(static_cast<size_t>(n), '\0');
    if (n > 0) env->GetByteArrayRegion(bytes, 0, n, reinterpret_cast<jbyte*>(s.data()));
    return s;
}

jbyteArray stringToBytes(JNIEnv* env, const char* data, size_t size) {
    jbyteArray out = env->NewByteArray(static_cast<jsize>(size));
    if (out && size > 0) env->SetByteArrayRegion(out, 0, static_cast<jsize>(size), reinterpret_cast<const jbyte*>(data));
    return out;
}

jbyteArray stringToBytes(JNIEnv* env, const std::string& s) { return stringToBytes(env, s.data(), s.size()); }

// Clears a pending Java exception, logging it; true if there was one.
bool clearException(JNIEnv* env, const char* where) {
    if (!env->ExceptionCheck()) return false;
    __android_log_print(ANDROID_LOG_ERROR, "Finstack/jni", "Exception in %s", where);
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}

void throwIllegalState(JNIEnv* env, const char* message) {
    jclass c = env->FindClass("java/lang/IllegalStateException");
    if (c) env->ThrowNew(c, message);
}

// ---------------------------------------------------------------- callbacks from the core

void logSink(void*, int level, const char* tag, const char* message) {
    int prio = ANDROID_LOG_INFO;
    switch (level) {
    case FS_LOG_DEBUG: prio = ANDROID_LOG_DEBUG; break;
    case FS_LOG_INFO: prio = ANDROID_LOG_INFO; break;
    case FS_LOG_WARN: prio = ANDROID_LOG_WARN; break;
    default: prio = ANDROID_LOG_ERROR; break;
    }
    std::string t = std::string("Finstack/") + (tag ? tag : "core");
    __android_log_print(prio, t.c_str(), "%s", message ? message : "");
}

void httpCallback(void* user, const fs_http_request* req, fs_http_reply* reply) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->http) {
        fs_http_reply_fail(reply, "no HTTP bridge");
        return;
    }
    env->PushLocalFrame(16);
    jbyteArray method = stringToBytes(env, req->method ? req->method : "GET");
    jbyteArray url = stringToBytes(env, req->url ? req->url : "");
    jbyteArray headers = stringToBytes(env, req->headers ? req->headers : "");
    jbyteArray body = req->body ? stringToBytes(env, req->body, req->body_len) : nullptr;

    jobject result = env->CallObjectMethod(ctx->http, g_httpExecute, method, url, headers, body,
                                           static_cast<jint>(req->timeout_ms));
    if (clearException(env, "HttpBridge.execute") || !result) {
        fs_http_reply_fail(reply, "the app's HTTP failed");
        env->PopLocalFrame(nullptr);
        return;
    }

    const jint status = env->GetIntField(result, g_resultStatus);
    if (status <= 0) {
        std::string error = bytesToString(env, static_cast<jbyteArray>(env->GetObjectField(result, g_resultError)));
        fs_http_reply_fail(reply, error.empty() ? "network error" : error.c_str());
    } else {
        std::string h = bytesToString(env, static_cast<jbyteArray>(env->GetObjectField(result, g_resultHeaders)));
        std::string b = bytesToString(env, static_cast<jbyteArray>(env->GetObjectField(result, g_resultBody)));
        fs_http_reply_set(reply, status, h.c_str(), b.data(), b.size());
    }
    env->PopLocalFrame(nullptr);
}

void secretGet(void* user, const char* key, fs_secret_reply* reply) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->secrets) return;
    env->PushLocalFrame(4);
    auto value = static_cast<jbyteArray>(env->CallObjectMethod(ctx->secrets, g_secretGet, stringToBytes(env, key)));
    if (!clearException(env, "SecretBridge.get") && value) {
        std::string v = bytesToString(env, value);
        fs_secret_reply_set(reply, v.c_str());
    }
    env->PopLocalFrame(nullptr);
}

void secretPut(void* user, const char* key, const char* value) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->secrets) return;
    env->PushLocalFrame(4);
    env->CallVoidMethod(ctx->secrets, g_secretPut, stringToBytes(env, key), stringToBytes(env, value));
    clearException(env, "SecretBridge.put");
    env->PopLocalFrame(nullptr);
}

void secretRemove(void* user, const char* key) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->secrets) return;
    env->PushLocalFrame(4);
    env->CallVoidMethod(ctx->secrets, g_secretRemove, stringToBytes(env, key));
    clearException(env, "SecretBridge.remove");
    env->PopLocalFrame(nullptr);
}

// ---------------------------------------------------------------- media reads (StreamBridge)

// A handle given to the core: a global ref to one StreamRead.
void streamOpen(void* user, const char* url, const char* headers, long long offset, int timeout_ms,
                fs_stream_reply* reply) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->streams) {
        fs_stream_reply_fail(reply, "no stream bridge");
        return;
    }
    env->PushLocalFrame(16);
    jobject result = env->CallObjectMethod(ctx->streams, g_streamOpen, stringToBytes(env, url ? url : ""),
                                           stringToBytes(env, headers ? headers : ""), static_cast<jlong>(offset),
                                           static_cast<jint>(timeout_ms));
    if (clearException(env, "StreamBridge.open") || !result) {
        fs_stream_reply_fail(reply, "the app's HTTP failed");
        env->PopLocalFrame(nullptr);
        return;
    }
    const jint status = env->GetIntField(result, g_streamResultStatus);
    if (status <= 0) {
        std::string error =
            bytesToString(env, static_cast<jbyteArray>(env->GetObjectField(result, g_streamResultError)));
        fs_stream_reply_fail(reply, error.empty() ? "network error" : error.c_str());
    } else {
        std::string h =
            bytesToString(env, static_cast<jbyteArray>(env->GetObjectField(result, g_streamResultHeaders)));
        jobject read = env->GetObjectField(result, g_streamResultRead);
        fs_stream_reply_set(reply, status, h.c_str(), read ? env->NewGlobalRef(read) : nullptr);
    }
    env->PopLocalFrame(nullptr);
}

long long streamRead(void*, void* handle, void* buf, size_t len) {
    JNIEnv* env = currentEnv();
    if (!env || !handle) return -1;
    auto read = static_cast<jobject>(handle);
    env->PushLocalFrame(4);
    auto buffer = static_cast<jbyteArray>(env->GetObjectField(read, g_streamReadBuffer));
    const jint cap = buffer ? env->GetArrayLength(buffer) : 0;
    const jint want = static_cast<jint>(std::min<size_t>(len, static_cast<size_t>(cap)));
    jint n = env->CallIntMethod(read, g_streamReadRead, want);
    if (clearException(env, "StreamRead.read")) n = -1;
    if (n > 0) env->GetByteArrayRegion(buffer, 0, std::min(n, want), static_cast<jbyte*>(buf));
    env->PopLocalFrame(nullptr);
    return n > 0 ? std::min(n, want) : n;
}

void streamCancel(void*, void* handle) {
    JNIEnv* env = currentEnv();
    if (!env || !handle) return;
    env->CallVoidMethod(static_cast<jobject>(handle), g_streamReadCancel);
    clearException(env, "StreamRead.cancel");
}

void streamClose(void*, void* handle) {
    JNIEnv* env = currentEnv();
    if (!env || !handle) return;
    env->CallVoidMethod(static_cast<jobject>(handle), g_streamReadClose);
    clearException(env, "StreamRead.close");
    env->DeleteGlobalRef(static_cast<jobject>(handle));
}

// ---------------------------------------------------------------- WebSockets (SocketBridge)

// A handle given to the core: a global ref to one SocketConn. What happens on it comes back through
// FinstackNative.socketEvent with the core's fs_socket pointer.
void* socketOpen(void* user, const char* url, const char* headers, fs_socket* socket) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->sockets) return nullptr;
    env->PushLocalFrame(8);
    jobject conn = env->CallObjectMethod(ctx->sockets, g_socketOpen, stringToBytes(env, url ? url : ""),
                                         stringToBytes(env, headers ? headers : ""),
                                         static_cast<jlong>(reinterpret_cast<intptr_t>(socket)));
    void* handle = nullptr;
    if (!clearException(env, "SocketBridge.open") && conn) handle = env->NewGlobalRef(conn);
    env->PopLocalFrame(nullptr);
    return handle;
}

int socketSend(void*, void* handle, const char* text) {
    JNIEnv* env = currentEnv();
    if (!env || !handle) return 0;
    env->PushLocalFrame(4);
    const jboolean sent = env->CallBooleanMethod(static_cast<jobject>(handle), g_socketSend, stringToBytes(env, text ? text : ""));
    const bool failed = clearException(env, "SocketConn.send");
    env->PopLocalFrame(nullptr);
    return !failed && sent ? 1 : 0;
}

void socketClose(void*, void* handle) {
    JNIEnv* env = currentEnv();
    if (!env || !handle) return;
    env->CallVoidMethod(static_cast<jobject>(handle), g_socketClose);
    clearException(env, "SocketConn.close");
    env->DeleteGlobalRef(static_cast<jobject>(handle));
}

// ---------------------------------------------------------------- events (EventBridge)

void eventSink(void* user, const char* type, const char* json) {
    auto* ctx = static_cast<Context*>(user);
    JNIEnv* env = currentEnv();
    if (!env || !ctx->events) return;
    env->PushLocalFrame(4);
    env->CallVoidMethod(ctx->events, g_eventOnEvent, stringToBytes(env, type ? type : ""),
                        stringToBytes(env, json ? json : "{}"));
    clearException(env, "EventBridge.onEvent");
    env->PopLocalFrame(nullptr);
}

Context* fromHandle(jlong handle) { return reinterpret_cast<Context*>(static_cast<intptr_t>(handle)); }

} // namespace

// Looks up the Kotlin classes once, on the app's class loader (later lookups from other threads might not see
// them).
extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* vm, void*) {
    g_vm = vm;
    JNIEnv* env = nullptr;
    if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) return JNI_ERR;

    jclass http = env->FindClass("com/andy/finstack/core/HttpBridge");
    jclass result = env->FindClass("com/andy/finstack/core/HttpResult");
    jclass secrets = env->FindClass("com/andy/finstack/core/SecretBridge");
    jclass streams = env->FindClass("com/andy/finstack/core/StreamBridge");
    jclass streamResult = env->FindClass("com/andy/finstack/core/StreamResult");
    jclass streamRead = env->FindClass("com/andy/finstack/core/StreamRead");
    jclass events = env->FindClass("com/andy/finstack/core/EventBridge");
    jclass sockets = env->FindClass("com/andy/finstack/core/SocketBridge");
    jclass socketConn = env->FindClass("com/andy/finstack/core/SocketConn");
    if (!http || !result || !secrets || !streams || !streamResult || !streamRead || !events || !sockets || !socketConn) {
        clearException(env, "JNI_OnLoad");
        return JNI_ERR;
    }

    g_httpResultClass = static_cast<jclass>(env->NewGlobalRef(result));
    g_httpExecute = env->GetMethodID(http, "execute", "([B[B[B[BI)Lcom/andy/finstack/core/HttpResult;");
    g_resultStatus = env->GetFieldID(result, "status", "I");
    g_resultHeaders = env->GetFieldID(result, "headers", "[B");
    g_resultBody = env->GetFieldID(result, "body", "[B");
    g_resultError = env->GetFieldID(result, "error", "[B");
    g_secretGet = env->GetMethodID(secrets, "get", "([B)[B");
    g_secretPut = env->GetMethodID(secrets, "put", "([B[B)V");
    g_secretRemove = env->GetMethodID(secrets, "remove", "([B)V");
    g_streamOpen = env->GetMethodID(streams, "open", "([B[BJI)Lcom/andy/finstack/core/StreamResult;");
    g_streamResultStatus = env->GetFieldID(streamResult, "status", "I");
    g_streamResultHeaders = env->GetFieldID(streamResult, "headers", "[B");
    g_streamResultError = env->GetFieldID(streamResult, "error", "[B");
    g_streamResultRead = env->GetFieldID(streamResult, "read", "Lcom/andy/finstack/core/StreamRead;");
    g_streamReadBuffer = env->GetFieldID(streamRead, "buffer", "[B");
    g_streamReadRead = env->GetMethodID(streamRead, "read", "(I)I");
    g_streamReadCancel = env->GetMethodID(streamRead, "cancel", "()V");
    g_streamReadClose = env->GetMethodID(streamRead, "close", "()V");
    g_eventOnEvent = env->GetMethodID(events, "onEvent", "([B[B)V");
    g_socketOpen = env->GetMethodID(sockets, "open", "([B[BJ)Lcom/andy/finstack/core/SocketConn;");
    g_socketSend = env->GetMethodID(socketConn, "send", "([B)Z");
    g_socketClose = env->GetMethodID(socketConn, "close", "()V");
    if (!g_httpExecute || !g_resultStatus || !g_resultHeaders || !g_resultBody || !g_resultError || !g_secretGet ||
        !g_secretPut || !g_secretRemove || !g_streamOpen || !g_streamResultStatus || !g_streamResultHeaders ||
        !g_streamResultError || !g_streamResultRead || !g_streamReadBuffer || !g_streamReadRead ||
        !g_streamReadCancel || !g_streamReadClose || !g_eventOnEvent || !g_socketOpen || !g_socketSend ||
        !g_socketClose) {
        clearException(env, "JNI_OnLoad");
        return JNI_ERR;
    }

    fs_set_log_sink(logSink, nullptr);
#if defined(__ANDROID__) && defined(FINSTACK_HAS_MPV)
    av_jni_set_java_vm(vm, nullptr);
#endif
    return JNI_VERSION_1_6;
}

extern "C" JNIEXPORT jbyteArray JNICALL Java_com_andy_finstack_core_FinstackNative_version(JNIEnv* env, jclass) {
    return stringToBytes(env, fs_version());
}

extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setLogLevel(JNIEnv*, jclass,
                                                                                       jint level) {
    fs_set_log_level(level);
}

extern "C" JNIEXPORT jlong JNICALL Java_com_andy_finstack_core_FinstackNative_create(JNIEnv* env, jclass,
                                                                                   jbyteArray config) {
    const std::string cfg = bytesToString(env, config);
    char* error = nullptr;
    fs_core* core = fs_core_create(cfg.c_str(), &error);
    if (!core) {
        std::string msg = std::string("Finstack core failed to start: ") + (error ? error : "unknown error");
        fs_string_free(error);
        throwIllegalState(env, msg.c_str());
        return 0;
    }
    auto* ctx = new Context;
    ctx->core = core;
    return static_cast<jlong>(reinterpret_cast<intptr_t>(ctx));
}

extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_destroy(JNIEnv* env, jclass,
                                                                                   jlong handle) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    fs_core_destroy(ctx->core);
    if (ctx->videoSurface) env->DeleteGlobalRef(ctx->videoSurface);
    if (ctx->http) env->DeleteGlobalRef(ctx->http);
    if (ctx->secrets) env->DeleteGlobalRef(ctx->secrets);
    if (ctx->streams) env->DeleteGlobalRef(ctx->streams);
    if (ctx->sockets) env->DeleteGlobalRef(ctx->sockets);
    if (ctx->events) env->DeleteGlobalRef(ctx->events);
    delete ctx;
}

// The WebSockets remote control opens (null goes back to none: phones have no built-in ones).
extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setSockets(JNIEnv* env, jclass,
                                                                                      jlong handle, jobject bridge) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    jobject old = ctx->sockets;
    ctx->sockets = bridge ? env->NewGlobalRef(bridge) : nullptr;
    if (ctx->sockets) {
        fs_socket_host host{ctx, socketOpen, socketSend, socketClose};
        fs_core_set_sockets(ctx->core, &host);
    } else {
        fs_core_set_sockets(ctx->core, nullptr);
    }
    if (old) env->DeleteGlobalRef(old);
}

// What happened on a socket the core opened: kind 0 opened, 1 a text message, 2 closed (text says why).
extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_socketEvent(JNIEnv* env, jclass,
                                                                                       jlong socket, jint kind,
                                                                                       jbyteArray text) {
    if (!socket) return;
    const std::string t = bytesToString(env, text);
    fs_socket_event(reinterpret_cast<fs_socket*>(static_cast<intptr_t>(socket)), kind, t.c_str());
}

extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setHttp(JNIEnv* env, jclass,
                                                                                   jlong handle, jobject bridge) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    if (ctx->http) env->DeleteGlobalRef(ctx->http);
    ctx->http = bridge ? env->NewGlobalRef(bridge) : nullptr;
    fs_core_set_http(ctx->core, ctx->http ? httpCallback : nullptr, ctx);
}

extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setSecrets(JNIEnv* env, jclass,
                                                                                      jlong handle, jobject bridge) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    if (ctx->secrets) env->DeleteGlobalRef(ctx->secrets);
    ctx->secrets = bridge ? env->NewGlobalRef(bridge) : nullptr;
    if (ctx->secrets) {
        fs_secret_store store{ctx, secretGet, secretPut, secretRemove};
        fs_core_set_secrets(ctx->core, &store);
    } else {
        fs_core_set_secrets(ctx->core, nullptr);
    }
}

extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setStreams(JNIEnv* env, jclass,
                                                                                      jlong handle, jobject bridge) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    jobject old = ctx->streams;
    ctx->streams = bridge ? env->NewGlobalRef(bridge) : nullptr;
    if (ctx->streams) {
        fs_stream_host host{ctx, streamOpen, streamRead, streamCancel, streamClose};
        fs_core_set_streams(ctx->core, &host);
    } else {
        fs_core_set_streams(ctx->core, nullptr);
    }
    if (old) env->DeleteGlobalRef(old);
}

extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setEvents(JNIEnv* env, jclass,
                                                                                     jlong handle, jobject bridge) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    // Stop events before swapping the bridge, so none arrives at a deleted reference.
    fs_core_set_event_sink(ctx->core, nullptr, nullptr);
    if (ctx->events) env->DeleteGlobalRef(ctx->events);
    ctx->events = bridge ? env->NewGlobalRef(bridge) : nullptr;
    if (ctx->events) fs_core_set_event_sink(ctx->core, eventSink, ctx);
}

// The Surface video draws on (null for none), and its size in pixels. The core holds a global reference to it
// until it's replaced; replacing it stops drawing to the old one before that reference goes.
extern "C" JNIEXPORT void JNICALL Java_com_andy_finstack_core_FinstackNative_setVideoSurface(JNIEnv* env, jclass,
                                                                                           jlong handle,
                                                                                           jobject surface,
                                                                                           jint width, jint height) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return;
    if (surface && ctx->videoSurface && env->IsSameObject(surface, ctx->videoSurface)) {
        // The same Surface, a new size.
        fs_core_video_window(ctx->core, static_cast<int64_t>(reinterpret_cast<intptr_t>(ctx->videoSurface)), width,
                             height);
        return;
    }
    jobject old = ctx->videoSurface;
    ctx->videoSurface = surface ? env->NewGlobalRef(surface) : nullptr;
    fs_core_video_window(ctx->core,
                         ctx->videoSurface ? static_cast<int64_t>(reinterpret_cast<intptr_t>(ctx->videoSurface)) : 0,
                         width, height);
    if (old) env->DeleteGlobalRef(old);
}

extern "C" JNIEXPORT jbyteArray JNICALL Java_com_andy_finstack_core_FinstackNative_call(JNIEnv* env, jclass,
                                                                                      jlong handle, jbyteArray method,
                                                                                      jbyteArray params) {
    Context* ctx = fromHandle(handle);
    if (!ctx) return stringToBytes(env, R"({"ok":false,"error":{"code":"internal","message":"core closed"}})");
    const std::string m = bytesToString(env, method);
    const std::string p = bytesToString(env, params);
    char* out = fs_core_call(ctx->core, m.c_str(), p.c_str());
    jbyteArray result = stringToBytes(env, out, out ? std::char_traits<char>::length(out) : 0);
    fs_string_free(out);
    return result;
}
