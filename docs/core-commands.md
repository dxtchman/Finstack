# Core commands

Every platform talks to the core with `fs_core_call(core, "<command>", "<params as JSON>")` (see
`core/include/finstack/finstack.h`). The reply is always one of:

```json
{"ok": true,  "result": ...}
{"ok": false, "error": {"code": "auth", "message": "Wrong username or password", "status": 401}}
```

## Error codes

| Code | Meaning | What screens do |
|---|---|---|
| `invalid_argument` | A parameter is missing or the wrong type | A bug in the app |
| `network` | No answer: DNS, connection, TLS, timeout | "Can't reach the server", offer Retry |
| `http` | The server answered with an unexpected status (`status` holds it) | Show the message |
| `auth` | Wrong credentials, or the server signed the user out | Back to sign-in for that account |
| `not_found` | No such account, theme or command | Show the message |
| `parse` | The server's answer couldn't be understood | Show the message |
| `unsupported` | A server type or feature not built yet | Show the message |
| `database` | The local database failed | Show the message, log it |
| `internal` | A bug | Show the message, log it |

## About

| Command | Params | Result |
|---|---|---|
| `core.info` | none | `version`, `platform`, `deviceName`, `deviceId`, `sqlite`, `schema`, `audioEngine`, `builtinHttp` |

## Servers and accounts

| Command | Params | Result |
|---|---|---|
| `server.discover` | `address`: what the person typed ("192.168.1.20", "media.example.com", a full URL) | A server: `kind`, `kindName`, `id`, `name`, `version`, `product`, `url`, plus `supported` and `note` (why not, when unsupported) |
| `auth.signIn` | `server` (from `server.discover`) or `address`; `username`; `password` | The account. Also caches its libraries, so `tabs.available` is right straight away |
| `auth.quickConnect.available` | `server` or `address` | `available`: whether the server has Quick Connect turned on |
| `auth.quickConnect.start` | `server` or `address` | `code` (show it large), `secret` (keep it for checking), `server` |
| `auth.quickConnect.check` | `server`, `secret` | `approved`; once approved, also `account`: the sign-in is finished as with `auth.signIn`. Poll every few seconds; a code that ran out (about 10 minutes) is `not_found` |
| `accounts.list` | none | Accounts: `id`, `server`, `userId`, `userName`, `createdAt` |
| `accounts.remove` | `accountId` | `removed`. Signs out on the server, forgets the token and the cached libraries |

Server kinds: `jellyfin`, `emby`, `plex`, `silo`, `navidrome`, `audiobookshelf`, `unknown`. Finstack signs in to
Jellyfin, Emby, Silo, Plex and Navidrome (or any Subsonic server); discovery also recognises Audiobookshelf, so the
app can say what it found. Emby is spoken to with its own header names (`X-Emby-Authorization`, `X-Emby-Token`) and its
own routes (the ones Jellyfin calls legacy), and has no Quick Connect. Navidrome and other Subsonic servers are
music only: their music folders are the libraries, every request is signed with the username, a salt and
md5(password + salt) (so the account keeps the password in the secret store), and the music copy is made whole each
time, since Subsonic can't say what changed. Folders aren't browsed there yet. Plex signs in only with a code
typed at plex.tv/link, through the `auth.quickConnect.*` commands (`auth.signIn` answers `unsupported`): the code
comes from plex.tv, and once it's linked the account keeps this server's own token from the account's servers.
Plex has ratings rather than favourites, so a favourite is five stars and taking it away clears the rating; its
Continue watching and Next up come from On Deck.

## Libraries and tabs

| Command | Params | Result |
|---|---|---|
| `tabs.available` | none | `tabs`: `id`, `title`, `libraryCount`, in bar order; only tabs with content, plus `profile` last |
| `libraries.list` | `accountId` (optional), `tab` (optional), `refresh` (default false), `imageWidth` (default 400) | `libraries` (`accountId`, `serverName`, `id`, `name`, `collectionType`, `tab`, `imageUrl`), `stale` (a server couldn't be reached: cached results shown), `errors` (`accountId`, `code`, `message`) |

Tab ids: `movies_tv`, `music`, `books`, `games`, `photos`, `drive`, `profile`.

Which tab a Jellyfin library goes to: movies, shows, collections, music videos and live TV go to Movies/TV;
music to Music; books to Books; photos and home videos to Photos; mixed libraries whose names contain "game",
"rom" or "emulat" to Games (Moonfin's rule), other mixed libraries to Movies/TV. Playlists aren't a library of
their own.

## Movies/TV

Items come back in one shape whatever the server (`MediaItem`):

- Always: `accountId`, `id`, `type`, `name`, `userData` (`played`, `favorite`, `positionMs`, `playCount`, and when
  known `playedPercent`, `unplayedCount`, `lastPlayed`), `images` (whichever of `primary`, `backdrop`, `thumb`,
  `logo`, `seriesPrimary` exist, as full URLs).
- When known: `originalTitle`, `sortName`, `overview`, `tagline`, `year`, `premiereDate`, `endDate`, `status`,
  `officialRating`, `communityRating`, `criticRating`, `runtimeMs`, `genres`, `studios`, `seriesId`, `seriesName`,
  `seasonId`, `seasonName`, `index` (episode or track number), `indexEnd` (double episodes), `parentIndex` (season
  or disc), `childCount`, `itemCount`, `isFolder`, `collectionType`, `albumId`, `album`, `albumArtist`, `artists`,
  `albumArtists`, `mediaType`, `container`, `dateCreated`, `primaryAspect`.
- On details only: `people` (`id`, `name`, `role`, `type`, `image`), `chapters` (`startMs`, `name`), `trailerUrls`,
  `mediaSources` (`id`, `name`, `container`, `size`, `bitrate`, `runtimeMs`, `defaultAudioIndex`,
  `defaultSubtitleIndex`, `streams`). A stream has `kind` (`video`, `audio`, `subtitle`), `index`, and when known
  `codec`, `language`, `title`, `displayTitle`, `default`, `forced`, `external`, `hearingImpaired`, `deliveryUrl`
  (external subtitles), `channels`, `width`, `height`, `bitDepth`, `bitrate`, `videoRange`, `videoRangeType`.

Item types: `movie`, `series`, `season`, `episode`, `boxset`, `person`, `album`, `artist`, `track`, `playlist`,
`music_video`, `video`, `folder`, `unknown`. Images inherit: an episode without art borrows its show's backdrop,
thumb and logo; a season borrows its show's poster; a song its album's cover.

| Command | Params | Result |
|---|---|---|
| `home.rows` | `tab` (default `movies_tv`), `limit` (default 16), `cached` (default false) | `rows` (`id`, `accountId`, `title`, `style`: `hero`, `wide` or `poster`, `items`), `stale`, `errors`. Movies/TV has the spotlight first (`hero`: up to eight films and shows with wide art, from Something to watch and the newest, taking turns; the first server's), Continue watching, Next up, Something to watch (unwatched films, a different few each time), Your favorites, then Latest in each library; empty rows are left out. With several servers each title ends " · server name". When every server fails, last time's rows come back with `stale` true. With `cached` true, last time's rows come straight from the phone without asking any server (empty when there are none), with `stale` true, so the page can draw at once. The servers' rows are asked for at the same time |
| `items.list` | `accountId`; optional `parentId`, `types`, `recursive` (default true), `sortBy` (default `name`), `descending`, `played` (true / false / absent), `favorite`, `resumable`, `genres`, `years`, `search`, `startsWith` (a letter, or `#` for digits and symbols), `personId`, `artistId`, `albumId`, `ids`, `start`, `limit` (1–500, default 100), `grid` (only what a poster grid shows: faster) | `items`, `total`, `start`. With a library as `parentId` and no `types`, lists what that library is browsed by (movies, shows, collections...); mixed folders are browsed one level at a time. `types: ["person"]` lists people |
| `items.get` | `accountId`, `id` | One item with details |
| `items.similar` | `accountId`, `id`, `limit` (default 12) | `items` |
| `items.letters` | `accountId`, `parentId`, `played`, `favorite`, `genres` (the same filters as the list) | `letters`: [letter, index] where each letter starts in the library sorted by name (for the letter scrubber), `total` |
| `media.taste.picker` | `accountId`, `genres` (optional: only films in them) | `genres` (the server's film and show genres), `films` (60 well-liked films, a few at random from the best 120), `picks` (what was picked before) |
| `media.taste.pick` | `accountId`, `genres`, `films` (`id`, `name`), or `skip` | The picks, kept with `asked: true`. The home page gets "Because you like <genre>" rows for two picked genres and "More like <film>" for one picked film |
| `media.taste.picks` | `accountId` | The picks (`asked`, `genres`, `films`) |
| `media.quick` | `accountId`, `text` ("something short and funny from the 90s"; empty = anything), `skip` (ids already offered) | `pick` (a film), `others` (up to 4 more), `understood` ("a short comedy from the 90s"), `reply` (the line offered with it), `exact` (false when nothing fit all of it). Unseen films unless the sentence says seen or again; the picked genres count a little. A later part of a series whose earlier films are unseen gives way to the first unseen one when it fits (the reply says so), else to another film |
| `items.genres` | `accountId`, `parentId` (optional), `types` (optional) | `genres`: names |
| `items.setPlayed` | `accountId`, `id`, `played` | `userData` as the server now has it |
| `items.setFavorite` | `accountId`, `id`, `favorite` | `userData` |
| `tv.seasons` | `accountId`, `seriesId` | `items` |
| `tv.episodes` | `accountId`, `seriesId`, `seasonId` (optional: all seasons) | `items` |
| `tv.nextUp` | `accountId`, `seriesId` | `item`: what the show's Play button starts (the server's next up, else the first episode in progress or unwatched outside the specials, else the first), or `null` |
| `search` | `query`, `limit` (default 24 per group), `accountId` (optional: every server) | `results` (`movies`, `series`, `episodes`, `collections`, `people`), `errors` |

Sorts: `name`, `dateAdded`, `year`, `premiereDate`, `rating`, `criticRating`, `runtime`, `datePlayed`,
`playCount`, `random`, `album`, `artist`, `index`.

Jellyfin 10.9 and later are asked at their current addresses (`/Items?userId=`, `/UserItems/Resume`,
`/UserPlayedItems`...); a server that answers 404 is asked again at the older `/Users/{userId}/...` address, so
10.8 works too.

## Music

The core keeps its own copy of each music library (artists, albums, songs) so browsing is instant and works
offline; `music.sync` refreshes it. Songs, albums and artists come back as `MediaItem`s (see Movies/TV), without
the details-only fields. A song's `normalizationGain` (dB, when the server measured it) drives volume leveling.

| Command | Params | Result |
|---|---|---|
| `music.sync` | `accountId`, `libraryId` (optional: every music library), `full` (default false) | As `music.status`. With a copy less than a week old and `full` false, asks only for what changed since (new and changed albums and songs, favourites and play counts; the artists whole), and when the counts then don't match the server's (something deleted, or added while the last copy ran) compares the ids: what's gone is removed, what's missing is asked for by id. Otherwise replaces the copy in one go, oldest first, 200 at a time, four pages at once. A page with no answer or a 5xx is asked for again up to five times, each pause twice as long (about 45 seconds in all). Sends `music.sync` events as it goes. A failure keeps the old copy and its message names the library ("Couldn't copy Music: …"). The playlists are copied too, and the music analyzer's `/jellywave/analysis.json` when the server offers it (asked for with its last ETag); a problem with either only goes to the log. A song played to its end counts as a play in the copy (Most played, Recently played) |
| `music.status` | `accountId` | `libraries` (`libraryId`, `syncedAt` (unix seconds), `artists`, `albums`, `songs`), and the totals `artists`, `albums`, `songs` |
| `music.artists` | `accountId`; optional `favorite`, `search`, `descending`, `start`, `limit` (1–1000, default 100) | `items`, `total`, `start`. Album artists, by name |
| `music.albums` | `accountId`; optional `sortBy` (`name`, `artist`, `year`, `dateAdded`, `random`), `descending`, `artistId`, `genre`, `family` (a genre family's `id` from `music.genres`), `favorite`, `search`, `start`, `limit` | `items`, `total`, `start` |
| `music.songs` | `accountId`; optional `sortBy` (`name`: by title, accents and a leading "the" ignored, not the server's sort name, which for songs starts with the disc and track; `album`, `artist`, `dateAdded`, `datePlayed`, `playCount`, `random`), `descending`, `albumId`, `artistId`, `genre` (a whole genre name), `family` (a genre family's `id`), `favorite`, `list` (a smart list: `favorites`, `recentlyAdded`, `recentlyPlayed`, `mostPlayed`; sets its own order), `search`, `start`, `limit` | `items`, `total`, `start` |
| `music.album` | `accountId`, `id` | `album`, `songs` (by disc and track) |
| `music.artist` | `accountId`, `id` | `artist`, `albums` (their own, newest first), `appearsOn` (others' albums they're on), `topSongs` (most played) |
| `music.search` | `accountId`, `query`, `limit` (default 20 per group) | `artists`, `albums`, `songs` |
| `music.lyrics` | `accountId`, `id` | `lines` (`timeMs`, -1 for words-only lyrics; `text`; `cues`: `pos` (a byte in the text) and `timeMs` for word timings), `timed`, `source` (`server`, `lrclib` or `""`). The server's lyrics first, then LRCLIB (timed beats words-only, the same recording within 5 seconds). Found lyrics are kept; words-only and none are looked for again after a week. `music.settings` `onlineLyrics: false` keeps it to the server |
| `music.waveform` | `accountId`, `id` | `bars`: 140 values from 0.04 to 1 (the song's loudness, for the seek bar), or `null`. From the music analyzer's waves file on the server (its 140 bytes asked for with a Range request), then kept |
| `music.palette` | `pixels`: a small copy of the cover as 0xAARRGGBB numbers (32 × 32 is plenty) | `colors`: two or three `#rrggbb`, the main one first. The cover's most vivid common colour, then clearly different ones ordered round the colour wheel, lifted when dark; when there's only one, its neighbours round the wheel join it |
| `music.genres` | `accountId`, `sortBy` (`songs`, the default: most songs first; or `name`), `tags` (default false) | `genres`: the familiar genres every song is filed under, one each, as the Sonica app sorts messy tags ("West Coast Hip Hop" is Hip-Hop & Rap, "Dance-Pop" is Pop, one odd tag steadied by the artist's other songs): `id`, `name`, `songs`, `albums`, `c1` and `c2` (the tile's gradient, `#aarrggbb`); and `unsorted` (songs with no usable tag). With `tags`: the tags as they are (`name`, `songs`, `albums`). Worked out after every copy of the library |
| `music.letters` | `accountId`, `kind` (`artists`, `albums`, `songs`, `playlists`), optional `favorite`, `family` (a genre family's albums or songs) | `letters` (`letter`, `start`): where each letter starts in that list sorted by name; `#` once for digits and symbols. For the letter scrubber |
| `music.folders` | `accountId`, optional `parentId` (default: the music library), `start`, `limit` (1–500, default 200) | `items`, `total`, `start`: one level of folders, albums and songs, asked of the server |
| `music.setFavorite` | `accountId`, `id` (a song, album or artist), `favorite` | `userData` as the server now has it; the copy is changed too |
| `music.playlists` | `accountId`, optional `search`, `start`, `limit` | `items` (playlists, with `childCount` and `runtimeMs`), `total`, `start`. Copied with the library |
| `music.playlist` | `accountId`, `id` | `playlist`, `songs` in order, each with its `playlistItemId` (the same song can be in twice) |
| `music.playlist.create` | `accountId`, `name`, optional `ids` (songs) | As `music.playlist`, for the new playlist |
| `music.playlist.add` | `accountId`, `id`, `ids` | As `music.playlist` |
| `music.playlist.remove` | `accountId`, `id`, `entryIds` (`playlistItemId`s) | As `music.playlist` |
| `music.playlist.delete` | `accountId`, `id` | `{}` |

Playing. Which songs: `albumId`, `artistId` or `ids` (songs missing from the copy are asked of the server). The
queue survives a restart (setting `music.queue`); the player picks it up paused where it left off.

| Command | Params | Result |
|---|---|---|
| `music.play` | `accountId`, which songs, optional `start` (index) or `startId` (song id), `shuffle`, `startMs` (where in the first song to begin, default 0) | The state. Replaces the queue. Shuffle with no song picked starts anywhere |
| `music.state` | none | The state (below) |
| `music.pause`, `music.resume`, `music.toggle` | none | The state |
| `music.next` | none | The state |
| `music.previous` | none | The state. More than 3 seconds in, back to the start of the song; otherwise the song before |
| `music.seek` | `positionMs` | The state |
| `music.stop` | none | The state. Stops and tells the server; the queue stays |
| `music.jump` | `entryId` | The state. Plays that queue entry; `not_found` if it isn't there |
| `music.queue` | none | The queue (below) |
| `music.queue.add` | `accountId`, which songs, `next` (default false: at the end) | The queue |
| `music.queue.move` | `from`, `to`: positions in the order shown | The queue. Works while shuffled: it moves the song in the shuffled order |
| `music.queue.remove` | `entryId` | The queue. Removing the song playing moves on to the next |
| `music.queue.clear` | none | The queue: only the song playing is left |
| `music.setShuffle` | `on` | The state. On: the song playing stays, everything else is mixed up after it. Off: back to the order it was added in, carrying on from the song playing |
| `music.setRepeat` | `mode`: `off`, `all`, `one` | The state |
| `music.sleep` | `minutes` (0 = off, up to a day) or `endOfSong: true`; `fade` (default true: the last 30 seconds fade out) | The state. When the time is up the music pauses; at the end of the song it stops there, and Play carries on with the next |
| `music.network` | `metered` (the phone is on mobile data) | `metered`. From the next song, streams at `mobileKbps` instead of `streamKbps` |
| `music.eq.presets` | none | `presets` (`name`, `group`, `own`): the built-in ones, then yours |
| `music.eq.preset` | `name`, `bands` (10, 15 or 31; default 10) | `name`, `bands`: the preset's gains for that layout (built-in presets are written for 10 and stretched) |
| `music.eq.layout` | `bands` (10, 15 or 31), optional `from` (gains in another layout) | `freqs`, `labels` ("31", "1k", "16k"), `bands`: `from` carried over, else flat |
| `music.eq.savePreset` | `name`, `bands` (10, 15 or 31 gains) | The preset; one of the same name is replaced |
| `music.eq.deletePreset` | `name` | `{}` |
| `music.eq.curve` | optional `sound` (default: the saved settings') | `hz` (96 points, 20 Hz to 20 kHz), `db` (the whole curve: correction, bands, bass, treble), `guardDb` (how far Prevent clipping turns things down) |
| `music.autoeq.search` | `query` | `headphones` (`name`, `source`, `path`), up to 200: every word found first, the plain model and the most trusted measurements first. AutoEQ's index is kept for two weeks |
| `music.autoeq.get` | `name`, `source`, `path` (from a search) | A correction (`name`, `source`, `preamp`, `filters`: `type` PK, LSC or HSC, `fc`, `gain`, `q`; `on`), to put in the sound settings as `correction` |
| `music.sing` | `on` (default true), optional `vocals` (0–1, how much of the vocals stays; remembered, default 0) | The state, with `vocals` (1 = off) and `singVocals`. The middle of the mix is turned down from 120 Hz to 9 kHz, where lead vocals sit. Meanwhile the PC companion on the server (`/jellywave/voice/karaoke/stems`) is asked to split the song into music and vocals; once it's ready (about 30 seconds) the song carries on from the same spot with them, the vocals mixed in at the slider's level, and the next song is asked for ahead. The state's `singStatus` says how it's going ("Getting this song ready for Sing mode… 40%", "PC vocals ✓", or why the on-phone filter is used). Not saved: each listen starts without it |
| `music.roomTune.sweep` | none | `sampleRate` (48000), `pre`, `post` (samples), `pcm`: the sweep (20 Hz–20 kHz, 6 s, about −9 dBFS) as 16-bit little-endian mono in base64. The app records `pre` samples of the room, then plays the sweep while recording, then `post` more |
| `music.roomTune.analyze` | `recording` (16-bit little-endian mono at 48 kHz, base64, from the start of the recording), `route` (the speaker's name) | `hz` (the 120-point grid), `measured` and `corrected` (dB), `summary` ("Found a 7 dB bump around 80 Hz… Your speaker plays down to about 45 Hz."), `profile`: a correction like `music.autoeq.get`'s, named "Room tuning: <route>", source "measured in your room", to put in the sound settings as `correction`. Boosts at most 4 dB, nothing below where the speaker stops, nothing in the background noise, fading out above 8 kHz. An inaudible sweep fails with "Couldn't hear the sweep…" |
| `music.forYou` | `accountId` | `mixes` (`id`, `kind`: daylist, onrepeat, picks ("Your Top Artists", from the first-run picks), daily (by genre family, picked genres first), genre (one per picked genre, up to four, with `c1` and `c2`), rediscover, fresh, favorites, mood, decade; `title`, `subtitle`, `count`, `covers`: up to four), as the Sonica app makes them from the listening log, play counts, favourites, genres and the analyzer's tempo and energy. Reshuffled every four hours; blocked songs and artists are left out |
| `music.mix` | `accountId`, `id` (from `music.forYou`) | `songs`, exactly as the card showed |
| `music.radio` | `accountId`, `id` (a song) | `songs`: the song, then up to 49 like it (same artist, genre, era, tempo and energy), at most 6 by its artist and 3 by any other |
| `music.instantMix` | `accountId`, `id` (a song, album, artist or genre) | `songs`: the server's own Instant mix (Jellyfin, Emby, Subsonic), as far as the library copy has them |
| `music.taste` | `accountId` | `listens`, `liked`, `leftOut` (`id`, `name`), `artists` and `genres` (`name`, `share` of the top one): what the taste model has learned. Plays add, skips (left within 30 seconds and 40% of the song) take away, halved every 90 days; favourites count; songs skipped twice in 30 days are left out |
| `music.taste.picks` | `accountId`, `check` (default false: also look on the server) | `asked` (picked or skipped already), `genres` (`id`, `name`, `c1`, `c2`), `artists` (names), `describe` ("Jazz • 2 artists"). With `check`, picks made on another device or in the Sonica app are fetched from the server (Jellyfin's display preferences "jellywave", key `sonicaTaste`) |
| `music.taste.picker` | `accountId`, optional `genres` (family ids picked so far), `query`, `withGenres` (default true) | `genres`: the familiar genres with at least three well-known artists (`id`, `name`, `c1`, `c2`, `songs`, `artistCount`, `artists`: the four best known, `images`); `artists` (`name`, `key`, `songs`, `image`, `genre`): what the search finds, else the well-known artists of the given genres taking turns, else the 60 best known. Well known: 3,000 Deezer fans (the analyzer's popularity numbers), or with no number two albums and ten songs here |
| `music.artistGenres.fetch` | `accountId`, `limit` (default 30, up to 200) | `fetched`, `left`. Looks up what the well-known artists play on MusicBrainz (their voted genres; only the artist's name is sent), one a second as MusicBrainz asks, best known first, and keeps it (looked up again after half a year). Then each artist is listed only under their main genre (another only when nearly as strong) and their songs lean that way, so a pop singer whose files say "Electronic" is under Pop. The app calls it after each copy of the library until `left` is 0 |
| `music.taste.pick` | `accountId`, `genres`, `artists`; or `skip` | `{}`. Saves the picks (here and on the server); For You makes mixes from them and leans toward the artists. Skipping the first time counts as asked; skipping later keeps the picks |
| `music.block` / `music.unblock` | `accountId`, `kind` (`song` or `artist`), `id` (a song's id, an artist's name), `name` | `blocked` (`kind`, `id`, `name`, `at`): left out of every mix and song radio |
| `music.blocked` | `accountId` | `blocked` |
| `music.spectrum` | `bands` (default 48, up to 128) | `bands`: what the speakers are playing now, 40 Hz to 16 kHz, 0–1 against the loudest band of the moment (for the visualizer; asked many times a second) |
| `music.dj` | `accountId`, `on` (default true) | The state. On: a set from today's daylist, every change blended, and a `music.dj.say` event (`text`, `mood`, and `wav`: a file on the phone when the PC voice made the line in time) as each song starts, for the app to play or speak. With the `djVoice` setting, each line is said better by the PC's writer (`/jellywave/voice/dj/write`, with the facts behind it, the `djMood` and the `profile.name` setting) and made by the PC voice while the song before plays. The `djMood` setting picks how the DJ talks |
| `music.dj.voices` | `accountId` | `voices` (`id`, `name`) the PC companion has (`/jellywave/voice/voices`), `chosen` (the `djVoice` setting), `mood` (the `djMood` setting), `moods` (`id`, `name`). Fails with why when the server has none or the PC is off |
| `music.sound.sync` | `accountId` | `songs` on the map, `changed`. Copies the PC's sound map (`/jellywave/voice/sound/vectors`, only when its ETag changed) to the phone for Sonic radio, Sonic Adventure and playlists from a sentence |
| `music.radioModes` | — | `modes` (`id`, `title`, `subtitle`: sonic, similar, continuous, album, reshuffle, random) and `mode`, the `radioMode` setting. With a mode on and repeat off, songs are added (marked `fromRadio`) as the last song in the queue plays |
| `music.sonicRadio` | `accountId`, `id` | `songs`: the song, then songs that sound like it on the sound map; `sonic` false when it fell back to song radio (no map, or the song isn't on it) |
| `music.adventure` | `accountId`, `from`, `to`, `steps` (0 = by distance, 6–24) | `songs`: a path from one song to the other that changes a little at a time. Needs the sound map |
| `music.prompt` | `accountId`, `text` | A playlist from a sentence ("an hour of chill 90s hip hop, no drake"): `id`, `title`, `summary` (what it understood), `exact`, `heard` (matched by sound through the PC), `songs`. Kept with the last 30 |
| `music.prompts` | `accountId` | `prompts` (`id`, `text`, `title`, `summary`, `count`, `at`), newest first |
| `music.prompt.songs` | `accountId`, `id` | `title`, `summary`, `songs` of a playlist made before |
| `music.prompt.delete` | `accountId`, `id` | Forgets a playlist made before |
| `music.dj.moods` | — | `moods` (`id`, `name`: normal, hype, chill, sassy, angry, sad, funny) and `mood`, the chosen one |
| `music.dj.sample` | `accountId`, `voice` ("" = the phone's voice), `name`, `mood` | `text`: the DJ saying hello in that mood ("Hey, I'm <name>. I'll be your DJ…"), and for a PC voice `wav`: a file on the phone with it said, made by the PC (the first can take a minute). Lines are kept on the phone, up to 40 MB |
| `music.duck` | `on` | `{}`: the music turned down while the DJ talks |
| `radio.search` | `query` (empty: the most listened to), `limit` (default 50) | `stations`: from radio-browser.info, as songs the player can queue (`id` "radio:…", `name`, `albumArtist`, `images.primary`, `streamUrl`, `radio`, `codec`, `bitrate`); HLS-only stations are left out |
| `radio.favorites` | none | `stations` you starred |
| `radio.favorite` | `station`, `on` (default true) | `stations` |
| `radio.play` | `station` | The state: the station plays live (no seeking, no plays reported) |
| `music.local.play` | `songs` (`id`, `title`, `artist`, `album`, `durationMs`, `path`: songs saved on the phone, from its media index), `start`, `shuffle` | The state: the songs play from their files (`file://`), nothing reported to a server |
| `music.settings.get` | none | The audio settings (below) |
| `music.settings.set` | any of the audio settings | The audio settings. Only what's given changes; applied straight away |

The state: `playing`, `buffering`, `positionMs` (now: screens move it on themselves while `playing`), `durationMs`,
`entryId`, `song` (or `null`), `index` (in the queue's order), `count`, `hasNext`, `shuffle`, `repeat`, `volume`,
`format` (the song as decoded, e.g. "FLAC 24-bit 96 kHz" or "MP3 320 kbps"), `output` (the device), and `blend` while two songs
overlap (`fromEntryId`, `toEntryId`, `progress` 0–1, `style`), else `null`; `speed`, `pitch`; `sleep`: `{minutes, leftMs, fade}`, `{endOfSong: true}` or `null`.

The queue: `entries` (`entryId`, `song`) in play order (the shuffled order while shuffled), `current` (entry id),
`index`, `shuffle`, `repeat`. The same song can be in it more than once; entries are told apart by `entryId`.

The audio settings (setting `music.settings`): `crossfadeSec` (0–12, 0 = gapless), `crossfadeSameAlbum` (default
false: songs from one album always play gapless), `automix` (on by default; beat-matched blends, with the analyzer's beats: the new song comes in at the old one's tempo and eases back to its own), `automixBeats` (8, 16, 32), `automixStyle` (`mix`, the default, `blend`, `bassswap`, `filter`, `echo`), `automixOrder` (default true: shuffles put close tempos side by side), `radioMode` (`off`, `sonic`, `similar`, `continuous`, `album`, `reshuffle`, `random`), `djVoice` (a PC voice's id, `""` = the phone's), `djMood` (`normal`, `hype`, `chill`, `sassy`, `angry`, `sad`, `funny`), `leveling` (`track` or `off`),
`volume` (0–1), `sound`: `eq` (`on`, `bands`: 10, 15 or 31 gains in dB, −12 to 12, at the standard frequencies, `preamp`, `bass`,
`treble`), `preventClipping` (default true), `correction` (from `music.autoeq.get` or `music.roomTune.analyze`, or `null`), `mono`, `balance` (−1 to 1), `width` (0–2, 1 = as recorded), `crossfeed`; `speed` (0.5–3) and `pitch`
(0.5–2, 1 = as recorded), set apart: a time stretch in the engine, then the resampler (both 1: the sound is
untouched); `skipSilence` (after 300 ms below −55 dB the rest of a quiet stretch is left out); `streamKbps` and
`mobileKbps` (the most a song streams at on Wi-Fi and on mobile data, kbit/s, 0 = the file as it is; default 0 and
192; the server converts above it); `onlineLyrics` (default true: lyrics may come from LRCLIB).

Songs that play through to the end, are skipped, paused or stopped are reported to the server (started, every 10
seconds, paused, resumed, stopped) so play counts, "recently played" and resume points stay right everywhere. A
song that can't be played is skipped, with a `music.error` event.

## Video

Films and episodes play through libmpv. The core asks the server how to play (direct play whenever the file
allows; otherwise the server converts it), reads the file through the app's own HTTP, picks the tracks, tells the
server how it's going, skips intros and finds the next episode. The app gives it somewhere to draw
(`fs_core_video_window`; Android: `FinstackNative.setVideoSurface`) and draws its controls from the state.

| Command | Params | Result |
|---|---|---|
| `video.open` | `accountId`, `itemId`, optional `startMs` (default 0: pass the item's `userData.positionMs` to resume), `mediaSourceId`, `audioIndex`, `subtitleIndex` (-2 = none) | The state. Tracks not given follow the playback settings. Pauses music. Server errors come back as errors and leave the state as it was |
| `video.state` | none | The state (below) |
| `video.pause`, `video.resume`, `video.toggle` | none | The state. Resume at the end starts again |
| `video.seek` | `positionMs`, or `offsetMs` (from where it is) | The state |
| `video.setAudio` | `index` (from `audio`) | The state. `not_found` if it isn't one |
| `video.setSubtitle` | `index` (from `subtitles`), -1 = off | The state |
| `video.setSpeed` | `speed` (0.25–4) | The state. Back to 1 for the next item |
| `video.setSubtitleDelay` | `ms` | The state |
| `video.setFit` | `fit`: `fit` (all of the picture), `fill` (the screen, cropped), `stretch` | The state |
| `video.skipSegment` | none | The state. To the end of the intro, recap or credits playing now; `not_found` if none is |
| `video.playNext` | none | The state. The next episode from its start, keeping the audio and subtitle languages chosen; `not_found` if there's none |
| `video.stop` | none | The state. Stops and tells the server |
| `video.settings.get` | none | The playback settings (below) |
| `video.settings.set` | any of the playback settings | The playback settings. Only what's given changes |

The state: `active` (false when nothing is open: then only `playing` too), `accountId`, `itemId`, `item` (a light
`MediaItem`), `method` (`DirectPlay` or `Transcode`), `loading`, `playing`, `paused`, `buffering`, `ended`,
`positionMs` (now: screens move it on themselves while `playing`), `durationMs`, `bufferedMs` (read ahead to),
`speed`, `audioIndex`, `subtitleIndex` (-1 none), `audio` (`index`, `title`, `language`, `codec`, `channels`,
`default`), `subtitles` (`index`, `title`, `language`, `codec`, `forced`, `default`, `external`,
`hearingImpaired`), `chapters` (`startMs`, `name`), `segments` and `segment` (the one playing now, if not already
skipped: `type` (`Intro`, `Outro`, `Recap`, `Preview`, `Commercial`), `startMs`, `endMs`, else `null`), `next`
(the next episode, a light `MediaItem`, or `null`; found shortly after an episode starts), `width`, `height`,
`fit`, `subtitleDelayMs`, `autoplayNext` and `skipIntro` (from the settings, for the screen), `error` (why it
couldn't play, else ""), and `info` (`aid`, `sid`: the player's own track numbers; `hwdec`: the hardware decoder in
use, "" for none; `videoCodec`), for a playback-info overlay.

The playback settings (setting `video.settings`): `maxBitrate` (bits per second, 0 = no limit), `audioLanguage`
("eng"; "" = the file's default), `subtitleMode` (`default`: the server's choice; `always`; `forced`: signs and
foreign lines only; `off`), `subtitleLanguage` (for `always`; "" = the audio's language), `subtitleScale` (0.5–3),
`skipIntro` (`ask`: the state shows the segment and the screen offers a button; `auto`; `off`), `autoplayNext`
(the screen counts down, then calls `video.playNext`), `hardwareDecoding`.

Reports to the server: started (where it started), every 10 seconds, paused, resumed, seeked, and stopped (the
whole length when it played to the end, so it counts as watched). A converted stream is asked for again to seek
or to change audio, and the old conversion is stopped.

## Connect: other devices

What plays on the user's other devices (a PC, a TV, a browser tab, another phone), signed in to the same Jellyfin
or Emby server: controlling them, taking what one plays over here (the same song and queue, from the same spot, and
stopping it there), or sending what plays here there. And the other way round: this app tells the server it takes
commands and keeps the server's WebSocket open, so other devices can see and control it. Plex and Navidrome have no
devices yet (left out of the list).

| Command | Params | Result |
|---|---|---|
| `connect.listen` | `on` (default true) | `connect.status`'s. Starts taking commands from other devices: on keeps the server's socket open; off keeps it only while something plays here and for ten minutes after (phones say off when they go to the background). Commands that come down it: play, pause, play/pause, next, previous, seek, rewind, fast forward, stop (stops here, keeping the queue), play these (now, next, last, shuffled, instant mix; films and episodes as the event `connect.playVideo`), volume, shuffle and repeat |
| `connect.watch` | `on` (default true), `fast` (the devices sheet is open) | `watching`. While on, the list is kept fresh: the server's live list of sessions over its socket when it's open (unless the server drops the socket when asked for it), else asked for every 12 seconds (4 when fast), with `connect.devices` events when anything changes. Off when no screen shows the devices |
| `connect.devices` | `refresh` (ask the servers now; otherwise a list up to 5 seconds old) | `devices` (below): this device first, then the others, playing first, then paused, then the ones doing nothing; `errors` (`accountId`, `serverName`, `message`) for servers that couldn't be asked |
| `connect.control` | `accountId`, `sessionId` (a device's `id`), `command`: `pause`, `resume`, `toggle`, `next`, `previous`, `stop`, `seek` (with `positionMs`) | `sent`. The list shows the change at once (and is asked again shortly). `invalid_argument` for another command |
| `connect.playHere` | `accountId`, `sessionId` | Music: the state, playing the device's song from where it is, with its queue and repeat. A film or an episode: `video` (`accountId`, `itemId`, `positionMs`, `item`) for the app to open its player at. Both with `stoppedThere` (false when the device takes no commands, like Sonicwave) and `device` (its name). `not_found` when nothing plays there |
| `connect.playThere` | `accountId`, `sessionId` | `sent` (how many songs), `device`. What plays here (the video, else the song with up to ten songs before it and 140 after, from that server) starts there from the same spot, and pauses here. `unsupported` when the device takes no commands; `invalid_argument` when what plays here is from another server or the phone |
| `connect.status` | none | `listening`, `always`, `watching`, `sockets` (`accountId`, `open`, `connecting`, `unsupported`, `failures`, `why`, `sessionsFeed`) |

A device: `id` (the server's session, "" for this one), `accountId`, `serverName`, `self`, `deviceId`, `name`,
`client` ("Finstack", "Jellyfin Web", "Sonicwave"), `version`, `kind` (`phone`, `tablet`, `tv`, `browser`,
`computer`: for its icon), `canControl` (it takes commands), `canPlay` and `canPlayVideo` (it can be sent music or
video), `item` (what it plays, as a song in the music lists, or `null`), `video`, `playing`, `paused`, `positionMs`
(now: its last report plus the time since while it plays; screens move it on themselves), `durationMs`,
`queueCount`, `queueIndex`, `volume` (0–100, -1 unknown), `shuffle`, `repeat`, `lastActive`.

While a song plays here, the reports to the server carry the queue around it (up to 100 songs from the same server,
in play order, each with its queue entry), the volume, shuffle and repeat, so another device can carry it on.

The sockets: Jellyfin's `/socket` (Emby's `/embywebsocket`), signed in with the token, the server told what this
app can do (`/Sessions/Capabilities/Full`) on every connection. Keep-alives go at half the time the server asks
for; a socket that drops or goes quiet for three minutes is opened again after 2 seconds, then 4, 8… up to a
minute. Desktops open them over the built-in HTTP client; phones and other hosts pass theirs in with
`fs_core_set_sockets` (Android: `SocketBridge`, over OkHttp).

## Diagnostics

| Command | Params | Result |
|---|---|---|
| `diagnostics.streamCheck` | `url`, `headers` (optional object), `offset` (default 0), `bytes` (default 1 MiB) | `size` (the whole file, -1 when unknown), `read`, `crc32` of what was read, `ms`. Reads the way the players do: on a core thread, through the app's media reads (`fs_core_set_streams`). Also sent as the event `diagnostics.streamCheck`. A server that can't be reached, or answers 404, is `network` |

## Events

The core reports some things without being asked, through `fs_core_set_event_sink` (Android: `FinstackCore.events`).
Each event has a type and JSON data.

| Type | Data | When |
|---|---|---|
| `diagnostics.streamCheck` | as the command's result | A stream check finished |
| `music.sync` | `accountId`, `libraryId`, `done`, `total` | Progress while a music library syncs |
| `music.state` | as `music.state` | Something about playing changed: song, playing or paused, seek, buffering, shuffle, repeat |
| `music.queue` | as `music.queue` | The queue changed |
| `music.error` | `entryId`, `message` | A song couldn't be played (it's skipped) |
| `video.state` | as `video.state` | Something about the video changed: loaded, playing or paused, buffering, tracks, the segment playing, the next episode, the end. Not sent for the position alone |
| `video.error` | `itemId`, `message` | The video couldn't be played |
| `connect.devices` | as `connect.devices` | The other devices changed: what they play, paused or playing, where they are, what they can do |
| `connect.playVideo` | `accountId`, `itemId`, `startMs` | Another device asked this one to play a film or an episode: the app opens its player there |

## Themes

| Command | Params | Result |
|---|---|---|
| `themes.list` | none | `id`, `name`, `tagline` of each built-in theme |
| `themes.get` | `id` | The theme document (format: `themes/README.md`) |
| `themes.current` | none | The chosen theme's document (setting `ui.theme`, default `cinema`) |
| `themes.validate` | `theme`: a theme document | `valid`, `problems` |

## Settings

| Command | Params | Result |
|---|---|---|
| `settings.get` | `key`, `default` (optional) | The stored JSON value, or `default` |
| `settings.set` | `key`, `value` (`null` deletes) | `key`, `value`. `ui.theme` must name a theme |

Known keys: `ui.theme` (theme id), `device.id` (set by the core), `cache.home.<tab>` (the last home rows, set by
the core), `music.settings` (the audio settings), `music.queue` (the saved queue, set by the core), `video.settings` (the playback settings).
