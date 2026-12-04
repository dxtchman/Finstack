# Roadmap

Eight phases. Nothing is called done until it has worked on a real device, not just in CI.

| Phase | Goal | Done when |
|---|---|---|
| 0. Foundations (done) | The monorepo builds everywhere; a bare Android app calls the C++ core | The APK lists your Jellyfin libraries on a phone |
| 1. Android: Movies/TV, Music, Profile | An Android app you can use every day on Jellyfin | A week as your only Jellyfin app with no blocking bug |
| 2. More servers, full Android | Emby, Plex, Silo, Navidrome; several servers at once; downloads, Chromecast, Android Auto; Automix, DJ Deck; theme editor and per-tab themes | One phone plays from Jellyfin, Plex and Navidrome in one session |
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
- [ ] Movies/TV in the core: the item model, home rows (Continue watching, Next up, Latest), library browsing with
  paging, sort and filter, item details, seasons and episodes, search, played and favourite
- [ ] Movies/TV screens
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
libmpv builds are made in CI and packed into the APK. Nothing has been checked on the phone yet. Each box gets
ticked once it has worked there.
