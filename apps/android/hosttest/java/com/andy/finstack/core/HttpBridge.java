package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

/** A pretend Jellyfin behind the same method the Kotlin HttpBridge has. */
public class HttpBridge {
    static Path fixtures;
    public String lastAuthorization = "";

    public HttpResult execute(byte[] method, byte[] url, byte[] headers, byte[] body, int timeoutMs) {
        String u = new String(url, StandardCharsets.UTF_8);
        String h = new String(headers, StandardCharsets.UTF_8);
        for (String line : h.split("\n")) if (line.startsWith("Authorization: ")) lastAuthorization = line.substring(15);
        try {
            if (!u.startsWith("http://192.168.1.20:8096")) return fail("Could not establish connection");
            String path = u.substring("http://192.168.1.20:8096".length());
            if (path.equals("/System/Info/Public")) return ok("jellyfin/system_info_public.json");
            if (path.equals("/Users/AuthenticateByName")) {
                String b = body == null ? "" : new String(body, StandardCharsets.UTF_8);
                return b.contains("\"Pw\":\"hunter2\"") ? ok("jellyfin/authenticate_by_name.json")
                        : new HttpResult(401, new byte[0], new byte[0], null);
            }
            if (path.startsWith("/UserViews")) return ok("jellyfin/user_views.json");
            if (path.equals("/Sessions/Logout")) return new HttpResult(204, new byte[0], new byte[0], null);
            return new HttpResult(404, new byte[0], new byte[0], null);
        } catch (Exception e) {
            return fail(e.toString());
        }
    }

    private static HttpResult ok(String fixture) throws Exception {
        byte[] b = Files.readAllBytes(fixtures.resolve(fixture));
        // An emoji in a library name must survive the trip (Java's "modified UTF-8" would mangle it).
        String s = new String(b, StandardCharsets.UTF_8).replace("\"Retro Games\"", "\"Retro Games 🎮\"");
        return new HttpResult(200, "Content-Type: application/json".getBytes(StandardCharsets.UTF_8),
                s.getBytes(StandardCharsets.UTF_8), null);
    }

    private static HttpResult fail(String why) {
        return new HttpResult(0, new byte[0], null, why.getBytes(StandardCharsets.UTF_8));
    }
}
