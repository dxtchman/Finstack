package com.andy.finstack.core;

/** Same JNI surface as app/src/main/java/com/andy/finstack/core/FinstackNative.kt. */
public final class FinstackNative {
    static { System.loadLibrary("finstack"); }
    public static native byte[] version();
    public static native void setLogLevel(int level);
    public static native long create(byte[] configJson);
    public static native void destroy(long handle);
    public static native void setHttp(long handle, HttpBridge bridge);
    public static native void setSecrets(long handle, SecretBridge bridge);
    public static native void setStreams(long handle, StreamBridge bridge);
    public static native void setEvents(long handle, EventBridge bridge);
    public static native void setSockets(long handle, SocketBridge bridge);
    public static native void socketEvent(long socket, int kind, byte[] text);
    public static native byte[] call(long handle, byte[] method, byte[] paramsJson);
    // A Surface on the phone; any object here (this build has no video player, so it's only held).
    public static native void setVideoSurface(long handle, Object surface, int width, int height);
}
