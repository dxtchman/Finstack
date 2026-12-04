// The JNI layer between the Android app and the Finstack core (finstack.h).
//
// Every string crosses as a UTF-8 byte array, never through NewStringUTF/GetStringUTFChars: those use Java's
// "modified UTF-8", which mangles emoji and other characters outside the basic plane (library and server names
// can hold them).
//
// The core calls back into Kotlin for HTTP (HttpBridge) and for the token store (SecretBridge). Those calls
// happen on the thread that called FinstackNative.call(), which is always a Java thread.
#include <jni.h>

#include <android/log.h>

#include <cstdint>
#include <string>

#include "finstack/finstack.h"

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

struct Context {
    fs_core* core = nullptr;
    jobject http = nullptr;     // global ref to an HttpBridge
    jobject secrets = nullptr;  // global ref to a SecretBridge
};

JNIEnv* currentEnv() {
    JNIEnv* env = nullptr;
    if (g_vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) return env;
#ifdef __ANDROID__
    g_vm->AttachCurrentThread(&env, nullptr);  // Android's jni.h takes JNIEnv**
#else
    g_vm->AttachCurrentThread(reinterpret_cast<void**>(&env), nullptr);  // the JDK's takes void**
#endif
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
    if (!http || !result || !secrets) return JNI_ERR;

    g_httpResultClass = static_cast<jclass>(env->NewGlobalRef(result));
    g_httpExecute = env->GetMethodID(http, "execute", "([B[B[B[BI)Lcom/andy/finstack/core/HttpResult;");
    g_resultStatus = env->GetFieldID(result, "status", "I");
    g_resultHeaders = env->GetFieldID(result, "headers", "[B");
    g_resultBody = env->GetFieldID(result, "body", "[B");
    g_resultError = env->GetFieldID(result, "error", "[B");
    g_secretGet = env->GetMethodID(secrets, "get", "([B)[B");
    g_secretPut = env->GetMethodID(secrets, "put", "([B[B)V");
    g_secretRemove = env->GetMethodID(secrets, "remove", "([B)V");
    if (!g_httpExecute || !g_resultStatus || !g_resultHeaders || !g_resultBody || !g_resultError || !g_secretGet ||
        !g_secretPut || !g_secretRemove) {
        clearException(env, "JNI_OnLoad");
        return JNI_ERR;
    }

    fs_set_log_sink(logSink, nullptr);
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
    if (ctx->http) env->DeleteGlobalRef(ctx->http);
    if (ctx->secrets) env->DeleteGlobalRef(ctx->secrets);
    delete ctx;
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
