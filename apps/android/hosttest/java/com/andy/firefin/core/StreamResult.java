package com.andy.firefin.core;

/** Same fields as StreamResult in app/src/main/java/com/andy/firefin/core/StreamBridge.kt. */
public final class StreamResult {
    public final int status;
    public final byte[] headers;
    public final byte[] error;
    public final StreamRead read;

    public StreamResult(int status, byte[] headers, byte[] error, StreamRead read) {
        this.status = status;
        this.headers = headers;
        this.error = error;
        this.read = read;
    }
}
