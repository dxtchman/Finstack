package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** Same methods as SocketConn in SocketBridge.kt; keeps what the core sent and whether it closed it. */
public final class SocketConn {
    public final String url, headers, thread;
    public final long socket;
    public final List<String> sent = new ArrayList<>();
    public volatile boolean closed = false;

    SocketConn(String url, String headers, long socket, String thread) {
        this.url = url;
        this.headers = headers;
        this.socket = socket;
        this.thread = thread;
    }

    public synchronized boolean send(byte[] text) {
        sent.add(new String(text, StandardCharsets.UTF_8));
        notifyAll();
        return !closed;
    }

    public synchronized void close() {
        closed = true;
        notifyAll();
    }

    public synchronized boolean awaitSent(String part, long ms) throws InterruptedException {
        long end = System.currentTimeMillis() + ms;
        while (System.currentTimeMillis() < end) {
            for (String s : sent) if (s.contains(part)) return true;
            wait(50);
        }
        return false;
    }

    public synchronized boolean awaitClosed(long ms) throws InterruptedException {
        long end = System.currentTimeMillis() + ms;
        while (!closed && System.currentTimeMillis() < end) wait(50);
        return closed;
    }
}
