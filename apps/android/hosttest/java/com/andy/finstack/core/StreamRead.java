package com.andy.finstack.core;

/** Same members as StreamRead in StreamBridge.kt, over bytes in memory. */
public final class StreamRead {
    public final byte[] buffer = new byte[64 * 1024];
    private final byte[] data;
    private int at;
    private volatile boolean cancelled;
    public static volatile int closed = 0;

    StreamRead(byte[] data, int at) {
        this.data = data;
        this.at = at;
    }

    public int read(int max) {
        if (cancelled) return -1;
        int n = Math.min(Math.min(max, buffer.length), data.length - at);
        if (n <= 0) return 0;
        System.arraycopy(data, at, buffer, 0, n);
        at += n;
        return n;
    }

    public void cancel() { cancelled = true; }

    public void close() { closed++; }
}
