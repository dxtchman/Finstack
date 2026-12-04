package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;

/** Same method as EventBridge.kt; keeps what arrived. */
public final class EventBridge {
    public final List<String> events = new ArrayList<>();
    public volatile String lastThread = "";

    public synchronized void onEvent(byte[] type, byte[] json) {
        lastThread = Thread.currentThread().getName();
        events.add(new String(type, StandardCharsets.UTF_8) + " " + new String(json, StandardCharsets.UTF_8));
    }
}
