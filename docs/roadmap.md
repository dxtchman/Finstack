# Roadmap

Eight phases. Nothing is called done until it has worked on a real device, not just in CI.

| Phase | Goal | Done when |
|---|---|---|
| 0. Foundations (done) | The monorepo builds everywhere; a bare Android app calls the C++ core | The APK lists your Jellyfin libraries on a phone |
| 1. Android: Movies/TV, Music, Profile | An Android app you can use every day on Jellyfin | A week as your only Jellyfin app with no blocking bug |
| 2. More servers, full Android, the full Sonica | Emby, Plex, Silo, Navidrome; several servers at once; downloads, Chromecast, Android Auto; the Music tab becomes the full Sonica (everything the Sonica app does); theme editor and per-tab themes | One phone plays from Jellyfin, Plex and Navidrome in one session, and the Music tab does everything the Sonica app does |
| 3. Desktop, Sidecar 1.0, Jellyfin plugin 1.0 | Linux (Qt 6), Windows (WinUI 3), Mac (SwiftUI/AppKit); Sidecar's music analysis and mixes; settings sync through the plugin | PC and phone share settings; Sidecar has analysed the whole music library |
| 4. iPhone, Books, Photos | The iPhone app with CarPlay; Books (ebooks, comics, audiobooks) and Photos everywhere; Sidecar subtitles and intro/credits detection | Runs on a real iPhone; Books and Photos work on Android, desktop and iPhone |
| 5. Games, Drive, smart search | Games (libretro, Moonbase-compatible), Drive, smart search and recommendations, photo search; community theme gallery | All seven tabs work on Android, desktop and iPhone |
| 6. TVs and web | Android/Google/Fire TV, Apple TV, Samsung and LG, Roku; Finstack web at /web/finstack | Each TV plays a 4K HDR movie and an album with only the remote |
| 7. Launch | Crash reporting (opt-in), accessibility, translations, security review, store releases | 1.0 in every store after a clean two-week public beta |

## Servers by tab

| Tab | Servers | Phase |
|---|---|---|
| Movies/TV | Jellyfin | 1 |
| Movies/TV | Emby, Plex, Silo | 2 |
| Music | Jellyfin | 1 |
| Music | Emby, Plex, Navidrome and any Subsonic server, Silo | 2 |
| Books | Audiobookshelf, Silo, Kavita, Komga, Calibre-Web and OPDS, Jellyfin/Plex books, local files | 4 |
| Photos | Immich, PhotoPrism, Jellyfin/Plex/Emby photos, Nextcloud Memories | 4 |
| Games | Jellyfin with Moonbase or the Finstack plugin; built-in libretro emulation | 5 |
| Drive | Nextcloud/ownCloud, WebDAV, SMB, Seafile, S3/Backblaze B2/MinIO | 5 |

## Phase 0 checklist

- [x] Monorepo with the Sonica engine in `core/audio`
- [x] CMake for the core; GitHub Actions for Android, Linux, Windows, Mac and an iPhone compile
- [x] Core: `finstack.h`, HTTP (built-in on desktop, the host's on phones), JSON, SQLite, logging, settings
- [x] Theme format and Cinema, Glass, Wave
- [x] Server-neutral model and the connector interface; Jellyfin connector
- [x] The APK lists your Jellyfin libraries on the S25 Ultra

## Phase 1 checklist

- [ ] Quick Connect sign-in
- [x] Movies/TV in the core: the item model, home rows (Continue watching, Next up, Latest), library browsing with
  paging, sort and filter, item details, seasons and episodes, search, played and favourite
- [x] Movies/TV screens
- [ ] Streaming reads through the phone's own HTTP, for the video and music players
- [ ] The video player: libmpv driven from C++, direct play, audio and subtitle tracks, resume, progress reported to
  Jellyfin
- [ ] One LGPL FFmpeg and libmpv built for Android in CI, shared by the video player and the Sonica engine
- [ ] Music: the Sonica player (gapless, two lanes, crossfade), library sync, a queue reorderable while shuffled, EQ
  and the sound chain, and the screens
- [ ] Lock screen, notification and headset controls (Media3 media session)
- [ ] Profile: playback and audio settings
- [ ] A week as Andy's only Jellyfin app with no blocking bug

Where it stands: everything above is built. The core's parts have tests that run in CI: the video player plays a
small clip with no screen or sound card, and the music player plays through a pretend sound card. The FFmpeg and
libmpv builds are made in CI and packed into the APK. On the S25 Ultra, Movies/TV works, and the music library (42,758 songs) now copies in about two minutes over
5G and shows in the Music tab. Playing music there hasn't been tried yet. The rest gets ticked once it has worked
there.

Speed (December 2026): connections to the server are reused, the home rows are asked for at the same time and
drawn from last time's copy while they load, artwork is kept on the phone, and the music library is copied four
pages at a time, waiting out short dropouts. On the phone over 5G the home page with its artwork is up in under a
second from a cold start.

## Phase 2 checklist

Servers and the rest of Android:

- [ ] Emby, Plex (a code at plex.tv/link), Silo and Navidrome/Subsonic
- [ ] Several servers at once: Continue watching, Next up and search merged across them
- [ ] Downloads for watching and listening offline, and an offline mode
- [ ] Chromecast and Android Auto
- [ ] Theme editor and per-tab themes

**The full Sonica in the Music tab.** Everything the Sonica app ([dxtchman/sonica](https://github.com/dxtchman/sonica))
does, inside the Music tab. Same rules as the rest of the app: the work (the library, mixes, analysis, the
sound) is C++ in the core and the Sonica engine (`core/audio`); each platform's screens are its own native UI
(Kotlin + Compose on Android), drawing what the core says.

- [ ] Library: Songs, Albums, Artists, Playlists, Folders and Genres with sorting and the letter scrubber; smart
  lists (Favorites, Recently added, Recently played, Most played, Downloaded); your own playlists and the
  server's
- [ ] Songs on the phone and on the servers in one library, with All / Phone / Server / Downloaded filters
- [ ] For You: mixes that learn your taste (the daylist, mood mixes, song radio, Instant mix) and the taste page
- [ ] Radio (internet stations) and podcasts
- [ ] Now playing as Sonica has it: tinted by the album art, swipe the cover or mini player to change songs, the
  waveform seek bar, synced lyrics with tap-to-seek
- [ ] Playback: speed and pitch, skip silence, sleep timer with fade-out or at the end of the song
- [ ] Sound: EQ with 10, 15 and 31 bands, presets and your own, Prevent clipping and the limiter, karaoke stems,
  headphone correction (AutoEQ), Room Tune (measure the room with the phone's microphone)
- [ ] Automix (beat-matched blends), the DJ Deck and DJ voices, with beat analysis on the phone or read from
  the analyzer's results
- [ ] Stats and Wrapped; importing listening history, liked songs and playlists from other apps
- [ ] Favorites both ways, plays reported, separate stream quality on mobile data, other devices (Chromecast and
  other Jellyfin apps) to play on
