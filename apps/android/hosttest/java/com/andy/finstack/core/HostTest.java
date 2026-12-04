package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.nio.file.Path;

/** Drives libfinstack's JNI layer the way the Android app does, on a desktop JVM. */
public final class HostTest {
    static int failures = 0;

    static void check(boolean ok, String what) {
        System.out.println((ok ? "ok    " : "FAIL  ") + what);
        if (!ok) failures++;
    }

    static String call(long core, String method, String params) {
        return new String(FinstackNative.call(core, method.getBytes(StandardCharsets.UTF_8),
                params.getBytes(StandardCharsets.UTF_8)), StandardCharsets.UTF_8);
    }

    public static void main(String[] args) {
        HttpBridge.fixtures = Path.of(args[0]);
        check(new String(FinstackNative.version(), StandardCharsets.UTF_8).matches("\\d+\\.\\d+\\.\\d+"), "version");

        try {
            FinstackNative.create("{\"dataDir\":\"\"}".getBytes(StandardCharsets.UTF_8));
            check(false, "a bad config throws");
        } catch (IllegalStateException e) {
            check(e.getMessage().contains("dataDir"), "a bad config throws IllegalStateException");
        }

        long core = FinstackNative.create(
                "{\"dataDir\":\":memory:\",\"platform\":\"android\",\"deviceName\":\"Andy’s S25 📱\"}"
                        .getBytes(StandardCharsets.UTF_8));
        check(core != 0, "create");
        HttpBridge http = new HttpBridge();
        SecretBridge secrets = new SecretBridge();
        FinstackNative.setHttp(core, http);
        FinstackNative.setSecrets(core, secrets);

        String found = call(core, "server.discover", "{\"address\":\"192.168.1.20\"}");
        check(found.contains("\"ok\":true") && found.contains("Andy's Server"), "server.discover through HttpBridge");

        String server = found.substring(found.indexOf("\"result\":") + 9, found.length() - 1);
        String bad = call(core, "auth.signIn", "{\"server\":" + server + ",\"username\":\"andy\",\"password\":\"x\"}");
        check(bad.contains("\"code\":\"auth\""), "wrong password -> auth error");

        String acc = call(core, "auth.signIn", "{\"server\":" + server + ",\"username\":\"andy\",\"password\":\"hunter2\"}");
        check(acc.contains("\"ok\":true"), "auth.signIn");
        check(secrets.values.size() == 1 && secrets.values.values().iterator().next()
                .equals("6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f"), "token stored through SecretBridge");
        check(http.lastAuthorization.contains("Device=\"Andy%E2%80%99s%20S25%20%F0%9F%93%B1\""),
                "device name reaches the server intact");

        String libs = call(core, "libraries.list", "{\"refresh\":true}");
        check(libs.contains("Retro Games 🎮"), "emoji survives the JNI round trip");
        String tabs = call(core, "tabs.available", "");
        check(tabs.contains("movies_tv") && tabs.contains("music") && tabs.contains("games"), "tabs.available");

        String id = acc.replaceAll("^.*?\"id\":\"([^\"]+)\".*$", "$1");
        call(core, "accounts.remove", "{\"accountId\":\"" + id + "\"}");
        check(secrets.values.isEmpty(), "sign-out removes the token");

        FinstackNative.setHttp(core, null);
        String noHttp = call(core, "server.discover", "{\"address\":\"192.168.1.20\"}");
        check(noHttp.contains("\"ok\":false"), "no HTTP bridge -> error, not a crash");

        FinstackNative.destroy(core);
        System.out.println(failures == 0 ? "All JNI checks passed" : failures + " JNI check(s) failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
