package com.andy.finstack.core;

import java.nio.charset.StandardCharsets;
import java.nio.file.Path;
import java.util.zip.CRC32;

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

    public static void main(String[] args) throws Exception {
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

        // Media reads and events come from threads the core starts, not from this one.
        StreamBridge streams = new StreamBridge();
        EventBridge events = new EventBridge();
        FinstackNative.setStreams(core, streams);
        FinstackNative.setEvents(core, events);
        CRC32 whole = new CRC32();
        whole.update(StreamBridge.FILE, 1_000_000, 300_000);
        for (int i = 0; i < 5; i++) {
            String r = call(core, "diagnostics.streamCheck", "{\"url\":\"http://192.168.1.20:8096/Videos/x/stream\","
                    + "\"headers\":{\"Authorization\":\"MediaBrowser Token=\\\"t\\\"\"},"
                    + "\"offset\":1000000,\"bytes\":300000}");
            if (i == 0) {
                check(r.contains("\"size\":1500000") && r.contains("\"read\":300000"), "streamCheck through StreamBridge: " + r);
                check(r.contains("\"crc32\":" + whole.getValue()), "the bytes arrive intact");
            }
        }
        check(streams.lastHeaders.contains("Range: bytes=1000000-"), "the core asks for the range");
        check(streams.lastHeaders.contains("Authorization: MediaBrowser Token=\"t\""), "headers pass through");
        check(!streams.lastThread.equals(Thread.currentThread().getName()), "reads run on a core thread (" + streams.lastThread + ")");
        synchronized (events) {
            check(events.events.size() == 5 && events.events.get(0).startsWith("diagnostics.streamCheck {"),
                    "events reach EventBridge");
        }
        check(StreamRead.closed >= 5, "reads are closed");
        String missing = call(core, "diagnostics.streamCheck", "{\"url\":\"http://192.168.1.20:8096/nothing\"}");
        check(missing.contains("\"code\":\"network\"") && missing.contains("404"), "a missing file is an error: " + missing);
        String offline = call(core, "diagnostics.streamCheck", "{\"url\":\"http://10.0.0.1/Videos/x\"}");
        check(offline.contains("Could not establish connection"), "no answer is an error");
        FinstackNative.setEvents(core, null);
        call(core, "diagnostics.streamCheck", "{\"url\":\"http://192.168.1.20:8096/Videos/x\",\"bytes\":10}");
        synchronized (events) {
            check(events.events.size() == 5, "no events once the bridge is removed");
        }

        // Remote control: the core opens the server's socket through SocketBridge on a thread of its own, hears
        // what comes down it through socketEvent, answers through SocketConn.send, and lets it go with close().
        SocketBridge sockets = new SocketBridge();
        FinstackNative.setSockets(core, sockets);
        call(core, "connect.listen", "{\"on\":true}");
        SocketConn conn = sockets.await(1, 5000);
        check(conn != null && conn.url.startsWith("ws://192.168.1.20:8096/socket?api_key=6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f"),
                "connect.listen opens the server's socket through SocketBridge");
        if (conn != null) {
            check(!conn.thread.equals(Thread.currentThread().getName()), "it's opened on a core thread (" + conn.thread + ")");
            check(conn.headers.contains("Authorization: MediaBrowser"), "signed in with the app's own header");
            FinstackNative.socketEvent(conn.socket, 0, new byte[0]);
            FinstackNative.socketEvent(conn.socket, 1,
                    "{\"MessageType\":\"ForceKeepAlive\",\"Data\":60}".getBytes(StandardCharsets.UTF_8));
            check(conn.awaitSent("\"KeepAlive\"", 5000), "keep-alives go back through SocketConn.send");
            FinstackNative.socketEvent(conn.socket, 2, "gone".getBytes(StandardCharsets.UTF_8));
            check(conn.awaitClosed(5000), "a closed socket is let go (SocketConn.close)");
            SocketConn again = sockets.await(2, 8000);
            check(again != null, "and opened again");
        }

        String id = acc.replaceAll("^.*?\"id\":\"([^\"]+)\".*$", "$1");
        call(core, "accounts.remove", "{\"accountId\":\"" + id + "\"}");
        SocketConn last = sockets.await(sockets.opened.size(), 100);
        check(last == null || last.awaitClosed(5000), "signing out closes the socket");
        FinstackNative.setSockets(core, null);
        check(secrets.values.isEmpty(), "sign-out removes the token");

        FinstackNative.setHttp(core, null);
        String noHttp = call(core, "server.discover", "{\"address\":\"192.168.1.20\"}");
        check(noHttp.contains("\"ok\":false"), "no HTTP bridge -> error, not a crash");

        // The video surface: held, swapped, resized and let go without leaking or misusing references.
        Object surfaceA = new Object(), surfaceB = new Object();
        FinstackNative.setVideoSurface(core, surfaceA, 1920, 1080);
        FinstackNative.setVideoSurface(core, surfaceA, 1080, 1920);
        FinstackNative.setVideoSurface(core, surfaceB, 1280, 720);
        FinstackNative.setVideoSurface(core, null, 0, 0);
        FinstackNative.setVideoSurface(core, surfaceA, 640, 360);  // still held at destroy: released there
        check(call(core, "core.info", "{}").contains("\"ok\":true"), "the core carries on after surface changes");

        FinstackNative.destroy(core);
        System.out.println(failures == 0 ? "All JNI checks passed" : failures + " JNI check(s) failed");
        System.exit(failures == 0 ? 0 : 1);
    }
}
