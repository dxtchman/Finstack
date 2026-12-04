package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;

/** A pretend server's media file behind the same method as StreamBridge.kt, honouring Range. */
public final class StreamBridge {
    static final byte[] FILE = new byte[1_500_000];
    static {
        for (int i = 0; i < FILE.length; i++) FILE[i] = (byte) (i * 31 + (i >> 9));
    }
    public volatile String lastHeaders = "";
    public volatile String lastThread = "";

    public StreamResult open(byte[] url, byte[] headers, long offset, int timeoutMs) {
        lastHeaders = new String(headers, StandardCharsets.UTF_8);
        lastThread = Thread.currentThread().getName();
        String u = new String(url, StandardCharsets.UTF_8);
        if (!u.startsWith("http://192.168.1.20:8096/")) {
            return new StreamResult(0, new byte[0], "Could not establish connection".getBytes(StandardCharsets.UTF_8),
                    null);
        }
        if (!u.contains("/Videos/")) return new StreamResult(404, new byte[0], null, null);
        int from = (int) offset;
        String h = offset > 0
                ? "Content-Range: bytes " + from + "-" + (FILE.length - 1) + "/" + FILE.length + "\nContent-Length: "
                        + (FILE.length - from)
                : "Content-Length: " + FILE.length;
        return new StreamResult(offset > 0 ? 206 : 200, h.getBytes(StandardCharsets.UTF_8), null,
                new StreamRead(FILE, from));
    }
}
