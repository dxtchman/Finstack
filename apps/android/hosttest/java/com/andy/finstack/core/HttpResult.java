package com.andy.finstack.core;

/** Same fields as the Kotlin HttpResult (@JvmField). */
public final class HttpResult {
    public final int status;
    public final byte[] headers;
    public final byte[] body;
    public final byte[] error;
    public HttpResult(int status, byte[] headers, byte[] body, byte[] error) {
        this.status = status; this.headers = headers; this.body = body; this.error = error;
    }
}
