# Phase 2 plan: the order of work

Phase 2's checklist is in [roadmap.md](roadmap.md). This page says what gets built in what order, and why.

The reference for the Music tab is the Sonica app, [dxtchman/sonica](https://github.com/dxtchman/sonica)
(package `com.andy.sonica`). It has about 14,000 lines of logic and 9,000 lines of screens. Its sound chain is
already C++ in `core/audio` (bit-identical, with golden tests). Everything else is still Kotlin there.
[dxtchman/sonica-cpp](https://github.com/dxtchman/sonica-cpp)'s `docs/port-map/` maps every Sonica feature to the
module it becomes. Read the matching page before porting a feature.

Rules for the port:

- Logic goes in the core, as `music.*` commands (and new areas where they fit), listed in
  [core-commands.md](core-commands.md). The Compose screens draw what the core says.
- Storage is the core's SQLite database, not Sonica's JSON files. Each new table gets a new migration.
- The features that need the PC go through Sidecar: DJ voices, karaoke stems, the sound map, credits and
  merging taste across devices. Without it they switch off quietly, as in Sonica.
- Each step ends with it working on the phone, then a roadmap tick.

## Order

1. **Speed (done).** Connections reused, home rows asked for together and drawn from last time's copy, artwork
   kept on the phone, the library copied four pages at a time with retries. The rest of speed comes with step 2:
   copying only what changed.
2. **The library** (built, apart from what's noted: copy only what changed, playlists, genres, folders, smart
   lists, the letter scrubber, favourites both ways and plays all work on the phone; making a playlist hasn't
   been tried there, and the Downloaded list waits for downloads).
   - Copy only what changed since last time (`MinDateLastSaved`), plus a full copy now and then to catch
     deletions.
   - Playlists (yours and the server's), Folders and Genres.
   - Sorting and the letter scrubber.
   - Smart lists: Favorites, Recently added, Recently played, Most played, Downloaded.
   - Favorites both ways, plays reported to the server.
   - The Music tab usable while the library copies.
3. **Now playing as Sonica has it** (done: the cover's colours, swipe the cover or mini player, synced lyrics with
   tap-to-seek and the analyzer's waveform all work on the phone).
   - Tinted by the album art (the colour is picked in the core).
   - Swipe to change songs.
   - Synced lyrics: the server's first, then LRCLIB, with tap-to-seek.
   - The waveform seek bar, read from the analyzer's `analysis.json` and waves file, else measured on the phone.
4. **Playback** (built: speed and pitch, skip silence, the sleep timer, mobile data quality; not tried on the phone yet). Speed and pitch, skip silence, the sleep timer (fade out, or stop at the end of the song), a
   separate stream quality on mobile data.
5. **Sound** (built: EQ with 10, 15 and 31 bands, presets and your own, the curve, Prevent clipping, AutoEQ headphone correction, Room Tune for speakers, sing mode's on-device vocal cut and the PC's vocals (stems from the companion behind the server); not tried on the phone yet).
   - EQ with 10, 15 and 31 bands, presets and your own (the DSP is already in `core/audio`; this is settings and
     screens).
   - Prevent clipping and the limiter.
   - Headphone correction (AutoEQ).
   - Karaoke: the on-device vocal cut, then Sidecar's stems.
   - Room Tune: the phone records, the core measures.
6. **For You** (built: the taste model from the listening log, daylist, On Repeat, Daily Mixes, Rediscover, Fresh
   Finds, Liked, ten moods, decades, song radio, Instant mix, the taste page, block, Sonica's genre families (the
   Genres list and every mix) and the first-run genre and artist picker, whose picks carry over from the Sonica app).
   - The listening log and taste model.
   - The daylist, mood mixes, song radio, Instant mix and the taste page.
   - Block and dislike, honoured by every mix.
7. **Automix and the DJ** (built: Sonicwave's Automix, blends on the analyzer's beats with the new song starting on
   the old one's beat at its tempo, styles picked per change from the songs' energy, lengths in beats, how far a
   tempo may be nudged, songs picked that mix in shuffles, radio and playlists, the blend's beat grid for the player;
   the DJ plays a daylist set and talks between songs, in a natural voice from the PC companion when one is chosen,
   else the phone's own speech).
   - Beat analysis (read from the analyzer, else measured on the phone) and beat-matched blends in the player.
   - The DJ Deck and DJ voices through Sidecar.
8. **The rest of Sonica.** Stats and Wrapped; importing history, liked songs and playlists from other apps;
   podcasts; internet radio; credits and artist info.
9. **More servers.** These don't depend on the steps above, so they can be built alongside them. Emby,
   Navidrome/Subsonic and Plex are built and tested against pretend servers; none has been tried on a real
   server from the phone yet.
   - Emby (close to Jellyfin)
   - Navidrome and any Subsonic server
   - Plex (a code at plex.tv/link)
   - Silo
   - Then several servers at once: Continue watching, Next up and search merged across them.
10. **Android.** Downloads and an offline mode, Chromecast, Android Auto, the theme editor and per-tab themes.

From trying it on the phone (December 2026), to fit in between the steps above:

- Songs were slow to start (11.8 s on the phone, 10.7 s of it FFmpeg reading megabytes to identify the file and
  reading through an MP3 to its resume point) and to seek: now about 1.3 s to start, 0.1 s to seek forward and
  1.1 s back (December 2026).
- Swipe the player up and down to open and close it (done).
- The spinning disc and the visualizer on now playing (done: tap the cover).
- Internet radio (done: radio-browser.info, in the Music tab).
- In the Glass theme, Movies/TV, Music, Profile and the player should look more like Apple's frosted glass (first pass
  done: frosted bar and mini player, translucent cards, chips, search box and Profile cards, the player over its
  blurred cover).
- Swipe between the Music tab's sections (For You, Albums, …) as in Sonica (done).
- Swipe the mini player down to hide it, and tuck the tab bar away (swipe it down or tap its handle); a small pill at
  the bottom brings them back (done).

Phase 2 is done when one phone plays from Jellyfin, Plex and Navidrome in one session and the Music tab does
everything the Sonica app does.
