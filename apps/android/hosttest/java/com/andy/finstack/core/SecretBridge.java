package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.util.HashMap;
import java.util.Map;

/** Same methods as the Kotlin SecretBridge, kept in memory. */
public class SecretBridge {
    public final Map<String, String> values = new HashMap<>();
    public byte[] get(byte[] key) {
        String v = values.get(new String(key, StandardCharsets.UTF_8));
        return v == null ? null : v.getBytes(StandardCharsets.UTF_8);
    }
    public void put(byte[] key, byte[] value) {
        values.put(new String(key, StandardCharsets.UTF_8), new String(value, StandardCharsets.UTF_8));
    }
    public void remove(byte[] key) { values.remove(new String(key, StandardCharsets.UTF_8)); }
}
