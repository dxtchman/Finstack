package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** Same method as SocketBridge.kt; keeps the sockets the core opened, for the test to drive. */
public final class SocketBridge {
    public final List<SocketConn> opened = new ArrayList<>();

    public synchronized SocketConn open(byte[] url, byte[] headers, long socket) {
        SocketConn c = new SocketConn(new String(url, StandardCharsets.UTF_8), new String(headers, StandardCharsets.UTF_8),
                socket, Thread.currentThread().getName());
        opened.add(c);
        notifyAll();
        return c;
    }

    /** The n-th socket opened (from 1), waiting up to ms for it. */
    public synchronized SocketConn await(int n, long ms) throws InterruptedException {
        long end = System.currentTimeMillis() + ms;
        while (opened.size() < n && System.currentTimeMillis() < end) wait(50);
        return opened.size() >= n ? opened.get(n - 1) : null;
    }
}
