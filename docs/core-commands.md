# Core commands

Every platform talks to the core with `ff_core_call(core, "<command>", "<params as JSON>")` (see
`core/include/firefin/firefin.h`). The reply is always one of:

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
| `core.info` | none | `version` (the core's), `appVersion` (the app's: `clientVersion`, what updates compare), `platform`, `deviceName`, `deviceId`, `sqlite`, `schema`, `audioEngine`, `builtinHttp` |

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

Server kinds: `jellyfin`, `emby`, `plex`, `silo`, `navidrome`, `audiobookshelf`, `unknown`. Firefin signs in to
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
| `music.sync` | `accountId`, `libraryId` (optional: every music library), `full` (default false) | As `music.status`. With a copy less than a week old and `full` false, asks only for what changed since (new and changed albums and songs, favourites and play counts; the artists whole), and when the counts then don't match the server's (something deleted, or added while the last copy ran) compares the ids: what's gone is removed, what's missing is asked for by id. Otherwise replaces the copy in one go, oldest first, 200 at a time, four pages at once. A page with no answer or a 5xx is asked for again up to five times, each pause twice as long (about 45 seconds in all). Sends `music.sync` events as it goes. A failure keeps the old copy and its message names the library ("Couldn't copy Music: …"). The playlists are copied too, the music analyzer's `/jellywave/analysis.json` when the server offers it (asked for with its last ETag), and the taste from your other devices (`music.taste.sync`); a problem with any of these only goes to the log. A song played to its end counts as a play in the copy (Most played, Recently played) |
| `music.status` | `accountId` | `libraries` (`libraryId`, `syncedAt` (unix seconds), `artists`, `albums`, `songs`), and the totals `artists`, `albums`, `songs` |
| `music.artists` | `accountId`; optional `favorite`, `search`, `descending`, `start`, `limit` (1–1000, default 100) | `items`, `total`, `start`. Album artists, by name |
| `music.albums` | `accountId`; optional `sortBy` (`name`, `artist`, `year`, `dateAdded`, `random`), `descending`, `artistId`, `genre`, `family` (a genre family's `id` from `music.genres`), `favorite`, `search`, `start`, `limit` | `items`, `total`, `start` |
| `music.songs` | `accountId`; optional `sortBy` (`name`: by title, accents and a leading "the" ignored, not the server's sort name, which for songs starts with the disc and track; `album`, `artist`, `dateAdded`, `datePlayed`, `playCount`, `random`), `descending`, `albumId`, `artistId`, `genre` (a whole genre name), `family` (a genre family's `id`), `favorite`, `list` (a smart list: `favorites`, `recentlyAdded`, `recentlyPlayed`, `mostPlayed`; sets its own order), `search`, `start`, `limit` | `items`, `total`, `start` |
| `music.album` | `accountId`, `id` | `album`, `songs` (by disc and track) |
| `music.artist` | `accountId`, `id` | `artist`, `albums` (their own, newest first), `appearsOn` (others' albums they're on), `topSongs` (most played) |
| `music.search` | `accountId`, `query`, `limit` (default 20 per group) | `artists`, `albums`, `songs` |
| `music.lyrics` | `accountId`, `id` | `lines` (`timeMs`, -1 for words-only lyrics; `text`; `cues`: `pos` (a byte in the text) and `timeMs` for word timings), `timed`, `source` (`server`, `lrclib` or `""`). The server's lyrics first, then LRCLIB (timed beats words-only, the same recording within 5 seconds). Found lyrics are kept; words-only and none are looked for again after a week. `music.settings` `onlineLyrics: false` keeps it to the server |
| `music.waveform` | `accountId`, `id` | `bars`: 140 values from 0.04 to 1 (the song's loudness, for the seek bar), or `null`; `shaped`: the same scaled to the song for the moving waveform (14% of the height at its quietest tenth, 60% at its loudest, so every song has room to pulse), or `null`. From the music analyzer's waves file on the server (its 140 bytes asked for with a Range request), then kept |
| `music.palette` | `pixels`: a small copy of the cover as 0xAARRGGBB numbers (32 × 32 is plenty) | `colors`: two or three `#rrggbb`, the main one first. The cover's most vivid common colour, then clearly different ones ordered round the colour wheel, lifted when dark; when there's only one, its neighbours round the wheel join it. `song`: always three `#rrggbb` for the waveform and the rings round the cover and the play button (Sonicwave's song gradient): a sweep from the cover's most vivid colour with real presence to another of its colours a third of the way round the wheel at most (through one between, or the shade halfway), or on to its neighbours; bright for the dark player; a grey cover's warm or cool sheen, chrome for black and white |
| `music.genres` | `accountId`, `sortBy` (`songs`, the default: most songs first; or `name`), `tags` (default false) | `genres`: the familiar genres every song is filed under, one each, as the Sonica app sorts messy tags ("West Coast Hip Hop" is Hip-Hop & Rap, "Dance-Pop" is Pop, one odd tag steadied by the artist's other songs): `id`, `name`, `songs`, `albums`, `c1` and `c2` (the tile's gradient, `#aarrggbb`); and `unsorted` (songs with no usable tag). With `tags`: the tags as they are (`name`, `songs`, `albums`). Worked out after every copy of the library |
| `music.letters` | `accountId`, `kind` (`artists`, `albums`, `songs`, `playlists`), optional `favorite`, `family` (a genre family's albums or songs) | `letters` (`letter`, `start`): where each letter starts in that list sorted by name; `#` once for digits and symbols. For the letter scrubber |
| `music.folders` | `accountId`, optional `parentId` (default: the music library), `start`, `limit` (1–500, default 200) | `items`, `total`, `start`: one level of folders, albums and songs, asked of the server |
| `music.setFavorite` | `accountId`, `id` (a song, album or artist), `favorite` | `userData` as the server now has it; the copy is changed too |
| `music.playlists` | `accountId`, optional `search`, `start`, `limit` | `items` (playlists, with `childCount` and `runtimeMs`), `total`, `start`. Copied with the library. With the first page (`start` 0) also `dj`: the playlists the DJ made from a sentence (`music.prompt`), newest first, for the top of the list (`id`, `name`, `kind` "dj", `text`, `summary`, `childCount`, `runtimeMs`, `covers`: up to four, `at`; open with `music.prompt.songs`, delete with `music.prompt.delete`), the ones whose title or sentence has the search words; and `djTotal`. `total` counts the server's only |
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
| `music.taste` | `accountId` | The taste profile: what the taste model has learned. `listens` (every song heard), `plays`, `skips`, `minutes` heard, `liked` (songs it counts as liked); `artists` (top 12: `name`, `key`, `id` and `image` when the library lists the artist, `share` of the top one, `percent` of everything liked) and `genres` (top 8: `id`, `name`, `c1`, `c2`, `share`, `percent`); `lately` (`artists`, `genres`: the same from the last two weeks or so); `mightLike` (up to 12 artists: `name`, `id`, `image`, `why`: "Sounds like X", "Played alongside X", "In playlists with X", "Works with X", "More Jazz"); `timeOfDay` (`id`, `label` "Mornings", `hours` "8 AM–noon", `genres`, `artists` names, only the parts of the day with listens); `for` and `against` (`label`, `count`, `weight`: what counts and how much); `leftOut` (`id`, `name`, `why` disliked or skipped, `kind` song or skips: undo with `music.unblock`); `blockedArtists` (`id`, `name`); `devices` (`name`, `listens`, `at`, `here`: where the listening came from); `how` (plain sentences on what the model uses). The model: a play adds 0.4 to 1 by how much of the song was heard (1 from 80%) plus 0.1 a minute heard (at most 0.6); a skip (left within 30 seconds and 40% of the song) takes away 1; both halve every 90 days (every 14 for `lately`). Favourite songs +3, songs on favourite albums +1, songs in your playlists +1 (+1.5 in two or more), the server's play counts a little (0.35 × ln(1 + plays)), favourite artists +4; disliked songs −6 and left out, songs skipped twice in 30 days left out until let back in, blocked artists left out. Artists and genre families add up their songs. Artists you might like: little played, close to the artists you like by genre family, by sound (the sound map, when there is one), by sittings (played within half an hour of them), by playlists or by songs together; they count when ranking songs you hardly know. What you play at each part of the day counts a little more at that time |
| `music.stats` | `accountId`, `period` (`week`: the last 7 days, `month`: the last 30 (default), `year`: this calendar year, `all`) | `period`, `label` ("Last 7 days", "2026", "All time"), `from`, `to`, `minutes` heard, `plays` (songs not skipped), `skips`, `songs`, `artists`, `albums`, `newArtists` (not heard before the period), `change` (minutes against the period before, in percent; null when there's nothing to compare); `topSongs` (`id`, `name`, `artist`, `albumId`, `image`), `topArtists` (`name`, `id`, `image`), `topAlbums` (`id`, `name`, `artist`, `image`), each up to 10 with `plays` and `minutes`; `topGenres` (up to 8: `id`, `name`, `c1`, `c2`, `plays`, `minutes`, `share` of the minutes); `byHour` (24) and `byWeekday` (7, Monday first) in minutes; `timeline` (`label`, `minutes`: the days of the week or month, the months of the year, or the years); `peakHour`, `peakWeekday` (0 = Monday; −1 with no plays); `busiestDay` (`date`, `label`, `minutes`) or null; `streak` (`current`: days in a row with music up to today, or yesterday when nothing has played yet today; `longest`); `personality` (`name`, `line`, as Wrapped's listening personality); `firstListen` (`at`, `id`, `name`, `artist`) or null; `devices` (`name`, `plays`, `minutes`). From the listening log, every device's (see `music.taste.sync`), in local time |
| `music.genreArtists` | `accountId` | For the Genres page: `artists` (up to 12: `name`, `id`, `image`, `why`, `genre`): artists you like and might like, taking turns; `genres`: by genre family id, up to 3 (`name`, `id`, `image`, `why`), from the ones you like and might like in it (its biggest artists when there are fewer than four), the first being the genre card's face. A different set every four hours on the clock (midnight, 4 am, 8 am, noon, 4 pm, 8 pm), the same within them: `slot`, `next` (when the next set comes, seconds since 1970) and `nextHour` |
| `music.taste.sync` | `accountId` | `sent` (whether this device's part changed and went to the server), `received` (listens new here), `devices` (other devices found). Each device keeps its listening log (the newest 3,000 listens of the last two years), blocks and unblocks in the user's display preferences on the server ("jellywave", key `taste.<device id>`), and adds every other device's to its own: listens it already has are skipped, and of a block and an unblock of the same thing the later one wins. So the taste, the stats and what's left out follow you to every device signed in as you (and back to a reinstalled app). `music.sync` does this at its end; a problem only goes to the log. Jellyfin and Emby only |
| `music.taste.picks` | `accountId`, `check` (default false: also look on the server) | `asked` (picked or skipped already), `genres` (`id`, `name`, `c1`, `c2`), `artists` (names), `describe` ("Jazz • 2 artists"). With `check`, picks made on another device or in the Sonica app are fetched from the server (Jellyfin's display preferences "jellywave", key `sonicaTaste`) |
| `music.taste.picker` | `accountId`, optional `genres` (family ids picked so far), `query`, `withGenres` (default true) | `genres`: the familiar genres with at least three well-known artists (`id`, `name`, `c1`, `c2`, `songs`, `artistCount`, `artists`: the four best known, `images`); `artists` (`name`, `key`, `songs`, `image`, `genre`): what the search finds, else the well-known artists of the given genres taking turns, else the 60 best known. Well known: 3,000 Deezer fans (the analyzer's popularity numbers), or with no number two albums and ten songs here |
| `music.artistGenres.fetch` | `accountId`, `limit` (default 30, up to 200) | `fetched`, `left`. Looks up what the well-known artists play on MusicBrainz (their voted genres; only the artist's name is sent), one a second as MusicBrainz asks, best known first, and keeps it (looked up again after half a year). Then each artist is listed only under their main genre (another only when nearly as strong) and their songs lean that way, so a pop singer whose files say "Electronic" is under Pop. The app calls it after each copy of the library until `left` is 0 |
| `music.taste.pick` | `accountId`, `genres`, `artists`; or `skip` | `{}`. Saves the picks (here and on the server); For You makes mixes from them and leans toward the artists. Skipping the first time counts as asked; skipping later keeps the picks |
| `music.block` / `music.unblock` | `accountId`, `kind` (`song` or `artist`; `music.unblock` also `skips`), `id` (a song's id, an artist's name), `name` | `blocked` (`kind`, `id`, `name`, `at`): left out of every mix and song radio. Unblocking `skips` lets a song left out for being skipped twice lately back in (the skips before stop counting). Unblocks are remembered, so they reach your other devices too |
| `music.blocked` | `accountId` | `blocked` |
| `music.spectrum` | `bands` (default 48, up to 128) | `bands`: what the speakers are playing now, 40 Hz to 16 kHz, 0–1 against the loudest band of the moment (for the visualizer; asked many times a second) |
| `music.viz` | none | Now playing's moving parts, as Sonicwave reads the music (asked about 30 times a second while Now playing shows): `levels`, 24 bands low to high, 0–1, leaning on what changes (a beat, a drop) more than on how loud it is, so loud songs still pulse; `bass` (the first three), `energy` (all of them), `playing`, `still` (everything back at rest after a pause: no need to ask again until it plays), `positionMs`, and `blend` as in the state. From 36 bands of the speakers' sound, 45 Hz–10 kHz, each mapped from −52..−6 dB (not scaled to the moment), eased the same however often it's asked |
| `music.dj` | `accountId`, `on` (default true) | The state (with `djSet`, the set's title, while the DJ is on). On: a set from today's daylist, every change blended, and a `music.dj.say` event (`text`, `mood`, and `wav`: a file on the phone when the PC voice made the line in time) as each song starts, for the app to play or speak. With the `djVoice` setting, each line is said better by the PC's writer (`/jellywave/voice/dj/write`, with the facts behind it, the `djMood` and the `profile.name` setting) and made by the PC voice while the song before plays. The `djMood` setting picks how the DJ talks. With a PC voice every line is said in it: one not ready as its song starts is said as soon as it is (within 20 s; the hello within a minute), else left out; the phone's voice (or Sidecar's backup voice) only with the `djFallback` setting. A voice or mood changed mid-session: lines made in the old one aren't said |
| `music.dj.voices` | `accountId`, `cached` (default false) | `voices` (`id`, `name`) the PC (Sidecar, `/jellywave/voice/voices`) has, `chosen` (the `djVoice` setting), `mood` (the `djMood` setting), `moods` (`id`, `name`). Fails with why when the server has none or the PC is off. Each answer is kept with Sidecar's picker lines; `cached`: the kept list at once, without asking the PC (empty the first time); `chosenMissing`: the chosen voice isn't one the PC has now (the pickers keep it shown as the choice and say so); `fallback`: the `djFallback` setting |
| `music.dj.warm` | `accountId` | `ok`: the PC was asked to load its voice now (in the background), as a DJ voice picker opens. The core also asks before each DJ line goes to the writer |
| `music.dj.play` | `wav`, `duck` (default false) | Plays a DJ line or a sample (a `wav` from `music.dj.say` or `music.dj.sample`) in the core, for desktop apps with no player of their own for it (Linux); `duck` turns the music down while it talks. Unsupported without libmpv |
| `music.dj.quiet` | — | Stops what `music.dj.play` is playing |
| `music.sound.sync` | `accountId` | `songs` on the map, `changed`. Copies the PC's sound map (`/jellywave/voice/sound/vectors`, only when its ETag changed) to the phone for Sonic radio, Sonic Adventure and playlists from a sentence |
| `music.automix` | none | `rows`: the Automix settings as every app shows them, worded by the core: `setting` (the audio setting it changes), `kind` (`switch` or `choice`), `title`, `detail` (a switch's line), `value`, `options` (`value`, `title`) and `note` (the chosen style's help) for a choice. Only the rows that apply: with Automix off just its switch (and Crossfade inside an album once there's a crossfade); with it on Style, Blend length, Pick songs that mix, Tempo matching and Blend inside an album. Apps change them with `music.settings.set` and ask again |
| `music.radioModes` | — | `modes` (`id`, `title`, `subtitle`: sonic, similar, continuous, album, reshuffle, random) and `mode`, the `radioMode` setting. With a mode on and repeat off, songs are added (marked `fromRadio`) as the last song in the queue plays |
| `music.sonicRadio` | `accountId`, `id` | `songs`: the song, then songs that sound like it on the sound map; `sonic` false when it fell back to song radio (no map, or the song isn't on it) |
| `music.adventure` | `accountId`, `from`, `to`, `steps` (0 = by distance, 6–24) | `songs`: a path from one song to the other that changes a little at a time. Needs the sound map |
| `music.prompt` | `accountId`, `text` | A playlist from a sentence ("an hour of chill 90s hip hop, no drake"): `id`, `title`, `summary` (what it understood), `exact`, `heard` (matched by sound through the PC), `songs`. Kept with the last 30 |
| `music.prompts` | `accountId` | `prompts` (`id`, `text`, `title`, `summary`, `count`, `at`), newest first |
| `music.prompt.songs` | `accountId`, `id` | `title`, `summary`, `songs` of a playlist made before |
| `music.prompt.delete` | `accountId`, `id` | Forgets a playlist made before |
| `music.dj.moods` | — | `moods` (`id`, `name`: normal, hype, chill, sassy, angry, sad, funny) and `mood`, the chosen one |
| `music.dj.sample` | `accountId`, `voice` ("" = the phone's voice), `name`, `mood` | `text`: the DJ saying hello in that mood ("Hey, I'm <name>. I'll be your DJ…"; for a PC voice the line Sidecar sent in `/voices`, which it makes ahead for every voice and mood), and for a PC voice `wav`: a file on the phone with it said. Lines are kept on the phone, up to 40 MB; the same line asked for twice at once is fetched once; one Sidecar's backup voice said (`X-Voice-Fallback`) fails with why, as the DJ wouldn't use it, unless `djFallback` (then played but not kept); a voice the PC doesn't have fails with "That voice isn't on your PC any more" |
| `music.dj.switch` | none | The state. "Switch it up", as Sonicwave's DJ: what's queued after the song playing goes, and a different kind of set plays now (even if paused): a few songs (four to six, two at most by one artist, leaning to your taste) picked from a For You mix, then the rest of that mix, both in tempo order with Pick songs that mix (`automixOrder`; the first song stays first). Never the kind playing nor the last two kinds it switched to (Sonicwave's order: On Repeat, your top artists, Daily Mixes, moods, genres, Rediscover, Fresh Finds, liked songs, decades), none of the songs the session's sets started with, and none of the artists of the last three sets or the song playing while another mix has three songs without them. The DJ says so (a `music.dj.say` event: an opener, why this set, the first song). The next switch is kept ready in the background, its line already made by the PC voice when there is one, so switching is instant. `invalid_argument` when the DJ isn't on |
| `music.duck` | `on` | `{}`: the music turned down while the DJ talks |
| `radio.search` | `query` (empty: the most listened to), `limit` (default 50) | `stations`: from radio-browser.info, as songs the player can queue (`id` "radio:…", `name`, `albumArtist`, `images.primary`, `streamUrl`, `radio`, `codec`, `bitrate`); HLS-only stations are left out |
| `radio.favorites` | none | `stations` you starred |
| `radio.favorite` | `station`, `on` (default true) | `stations` |
| `radio.play` | `station` | The state: the station plays live (no seeking, no plays reported) |
| `music.local.play` | `songs` (`id`, `title`, `artist`, `album`, `durationMs`, `path`: songs saved on the phone, from its media index), `start`, `shuffle` | The state: the songs play from their files (`file://`), nothing reported to a server |
| `music.settings.get` | none | The audio settings (below) |
| `music.settings.set` | any of the audio settings | The audio settings. Only what's given changes; applied straight away |

The state: `playing`, `buffering`, `positionMs` (now: screens move it on themselves while `playing`), `durationMs`,
`entryId`, `song` (or `null`), `index` (in the queue's order), `count`, `hasNext`, `shuffle`, `repeat`, `volume`, `dj` and `djSet` (the DJ's set playing, while it's on),
`format` (the song as decoded, e.g. "FLAC 24-bit 96 kHz" or "MP3 320 kbps"), `output` (the device), and `blend` while two songs
overlap, else `null`; `speed`, `pitch`; `sleep`: `{minutes, leftMs, fade}`, `{endOfSong: true}` or `null`.

The blend, for the player screen (Sonicwave's moving waveform: the old song's waveform slides out to the left as the
new one's comes in, with the label under the seek bar fading out as it ends): `fromEntryId`, `toEntryId`,
`fromSongId`, `toSongId` (for `music.waveform`), `progress` (0–1), `elapsedMs` and `fadeMs` (how long it lasts: a
screen runs the clock itself from these), `style` (`blend`, `bassswap`, `filter`, `echo`), `styleName` ("Bass
swap"), `automix` (false: the crossfade setting's), `beatMatched`, and `label`: what the player shows under the seek
bar ("Automix • Bass swap", or "Crossfade"). Beat-matched blends also have the beat grid: `beatMs` (the old song's
beat), `bpm` (counted the way DJs do, 78–175), `beats` (the blend's length in beats), `beat` (which of them is
playing, from 1) and `tempoPercent` (how far the new song's tempo is nudged at the start; it eases back to its own
over the 8 seconds after the blend). A `music.state` event comes as each blend starts and ends.

The queue: `entries` (`entryId`, `song`) in play order (the shuffled order while shuffled), `current` (entry id),
`index`, `shuffle`, `repeat`. The same song can be in it more than once; entries are told apart by `entryId`.

The audio settings (setting `music.settings`): `crossfadeSec` (0–12, 0 = gapless), `crossfadeSameAlbum` (default
true: songs from one album blend like any others; off, they play gapless as recorded, with Automix too; the DJ always
blends; switched on once for settings saved before it was the default, under `music.albumBlendDefault`), `automix` (on by default; every change blends: beat-matched with the analyzer's beats when both tempos are known and close enough, the new song starting on the old one's bar exactly on its beat at the old one's tempo and easing back to its own; otherwise a blend over the crossfade length, 6 seconds when it's off, shortened for short songs; never into or out of live radio, nor a song on repeat), `automixBeats` (8, 16, 32), `automixStyle` (`mix`, the default: the best style for each change from the two songs' energy and whether their beats line up, never the same style more than three times running; `blend`, `bassswap`, `filter`, `echo`), `automixStretch` (how far a tempo may be nudged to match, in percent: 4, 8 (the default) or 12, kept within 2–16), `automixOrder` (Pick songs that mix, default true: shuffles, radio's songs and the DJ's sets (`music.dj`, `music.dj.switch`: the song it opens with stays first) go in tempo order, double and half time counting as the same tempo; in a playlist (not shuffled, not the DJ's set, not one album) a song from the next dozen that blends moves up to play next when the next one won't), `radioMode` (`off`, `sonic`, `similar`, `continuous`, `album`, `reshuffle`, `random`), `djVoice` (a PC voice's id, `""` = the phone's), `djMood` (`normal`, `hype`, `chill`, `sassy`, `angry`, `sad`, `funny`), `djFallback` (default false: a line the PC voice didn't make in time is left out; true: the phone's voice says it), `leveling` (`track` or `off`),
`volume` (0–1), `sound`: `eq` (`on`, `bands`: 10, 15 or 31 gains in dB, −12 to 12, at the standard frequencies, `preamp`, `bass`,
`treble`), `preventClipping` (default true), `correction` (from `music.autoeq.get` or `music.roomTune.analyze`, or `null`), `mono`, `balance` (−1 to 1), `width` (0–2, 1 = as recorded), `crossfeed`; `speed` (0.5–3) and `pitch`
(0.5–2, 1 = as recorded), set apart: a time stretch in the engine, then the resampler (both 1: the sound is
untouched); `skipSilence` (after 300 ms below −55 dB the rest of a quiet stretch is left out); `streamKbps` and
`mobileKbps` (the most a song streams at on Wi-Fi and on mobile data, kbit/s, 0 = the file as it is; default 0 and
192; the server converts above it); `onlineLyrics` (default true: lyrics may come from LRCLIB); Now playing's
`keepScreenOn` (default true: the screen stays on while it shows), `discArt` (default true: the song as a spinning
record, else its square cover) and `vizPulse` (default true: the bars round the cover and the waves round the play
button).

Songs that play through to the end, are skipped, paused or stopped are reported to the server (started, every 10
seconds, paused, resumed, stopped) so play counts, "recently played" and resume points stay right everywhere. A
song that can't be played is skipped, with a `music.error` event.

## DJ Deck

Two decks and a mixer played by hand, as in Sonicwave (not Automix). Each deck holds a whole song in memory, so
cueing, looping, jumping and scratching are instant; the mixing, tempo, key lock, sync, cues, loops, EQ and filter
are the Sonica engine's (`sonica::deck`). The deck plays through the music player's own output: the first time a
deck makes a sound (play, a held CUE or hot cue, a hand on the platter) the music pauses and the player plays the
deck's mix instead (the volume still applies); closing the deck, or starting music or a video, gives the output back
and stops both decks (their songs stay loaded). The beat grid is the analyzer's (`analysis.json`); a song it hasn't
measured is measured on the deck once 20 seconds of it are in (the analyzer's own measuring). Tempos are counted the
way DJs do (78–175 BPM). Cue points and hot cues are kept with each song (setting `dj.deck.cues.<account>:<song>`).

Controls are named `A.<what>`, `B.<what>` and `mix.<what>`: `play`, `cue`, `sync`, `keylock`, `pfl` (headphone
cue), `load`, `hot1`…`hot8` (and `hot1.clear`…), `loop` (the deck's loop length), `loop0.25`…`loop32`, `loopHalf`,
`loopDouble`, `loopIn`, `loopOut`, `reloop`, `jumpBack`, `jumpFwd` (4 beats, 16 with Shift), `jump-1`…`jump8`,
`nudgeDown`, `nudgeUp` (held), `tempoDown`, `tempoUp` (0.1%, 1% with Shift), `tempoReset`, `range` (±8, 16, 50%),
`jogTouch`, `killLo`, `killMid`, `killHi`; `mix.center`, `mix.curve` (smooth or sharp crossfader), `mix.quantize`,
`browse.load`, `shift`. Hot cues and CUE play while held when the deck is stopped.

| Command | Params | Result |
|---|---|---|
| `dj.deck.open` | `accountId` (whose songs the list shows) | The state. The deck screen opened |
| `dj.deck.close` | none | `{}`. Both decks stop, the output goes back to the music player, the headphones output closes |
| `dj.deck.state` | none | The state (below). Screens ask for it every frame while the deck shows |
| `dj.deck.send` | `accountId`, `ids` (or `albumId`, `artistId`) | `added`, `message` ("On the DJ Deck's list", "3 songs on the DJ Deck's list"). The song menu's Send to DJ Deck: onto the DJ list, and each straight onto a deck that has nothing on it |
| `dj.deck.load` | `deck` (`A`/`B`), `accountId` and `id`, or `song` | The state. A playing deck that can be heard isn't replaced: the state's `message` says "Deck A is playing: stop it (or pull its fader down) to load another song" |
| `dj.deck.press` | `control`, `down` (left out: pressed and let go) | The state. A button |
| `dj.deck.set` | `control`, `value` | `{}`. A fader or knob in its own units: `A.tempo`, EQ (`A.eqHi`, `A.eqMid`, `A.eqLo`), `A.filter` and `mix.xfader` −1 to 1 (EQ all the way down is a kill, up +6 dB; the filter low-passes left and high-passes right); `A.trim` in dB (±12); `A.fader`, `mix.master`, `mix.cueMix` (headphones: cue to master) and `mix.phones` 0 to 1; `A.seek` 0 to 1 of the song |
| `dj.deck.jog` | `deck`, `turns` | `{}`. The platter (or the waveform, dragged) turned: with `A.jogTouch` held it scratches (one turn is 1.8 s, a record at 33⅓), else it bends the tempo while playing or moves through the song while stopped |
| `dj.deck.key` | `key` (a lowercase letter or digit, `;`, `,`, `.`, `/`, `f1`…`f12`, `space`, `enter`, `left`, `right`, `up`, `down`), `down`, `shift` | `handled`, and `help` true for `?` (Shift+/): the screen shows the keys. The computer keyboard as a controller, laid out like Mixxx's: deck A on the left hand, deck B on the right; held arrows glide the crossfader, Shift+arrow loads the chosen song on deck A or B, up and down choose a song, Enter loads it on a free deck |
| `dj.deck.keys` | none | `hints` (control → the key printed on its button) and `help` ([keys, what] for the keys card) |
| `dj.deck.label` | `control` | `label`: what a control is called ("Deck A: Play / pause") |
| `dj.deck.browse` | any of `accountId`, `tab` (`sets`, `list`, `all`), `query`, `style`, `newSet` (true: another set), `select` (a row), `move` (rows), `refresh` | The song list: `tab`, `tabs` (`id`, `title`: "Sets", "DJ list (2)", "All songs"), `query`, `items` (`song`, `bpm`, `energy` for a set's songs, `onDeck` 0, 1 or −1), `selected`, `version`, `empty` (what to say when there's nothing); for Sets `styles` (`id`, `name`, `count`, `text` "House · 24": the styles with at least eight measured songs), `style` and `tip` (how it's usually mixed). A set is about 18 songs in the style's tempo range (half and double time counted, the tempo most share), two per artist at most, favourites and songs played a lot more likely, ordered warm-up, build, peak and a closer |
| `dj.deck.sets.apply` | none | The state. "Use its settings": the style's crossfader curve and loop length ("House: smooth crossfader, 16-beat loops") |
| `dj.deck.sets.queue` | none | The song list. "Add to DJ list": the set's songs onto the DJ list |
| `dj.deck.wave` | `deck`, `from` (a point) | `from`, `steps`, `step` (frames a point), `rate`, `perSec` (points a second), `total` (seconds), `done`, `data`: base64, three bytes a point from `from` on (the loudest bass, mids and highs, 0–255). Screens keep what they have and ask from where they got to while `steps` grows |
| `dj.deck.midi` | `messages`: `[[status, data1, data2], ...]` from a controller | `{}`. Notes and control changes, mapped to controls; 14-bit faders (a control change on 32–63 after its coarse half); jog wheels and the browse knob relative (64 = still) |
| `dj.deck.midi.devices` | `names`: the controllers connected now | The state's `midi`. A newly connected controller gets its built-in mapping (Pioneer DDJ-400 and DDJ-FLX4) unless one was learned |
| `dj.deck.midi.learn` | `on`, or `target` (a control picked on screen) | The state's `midi`. Learn: the next note or control change from the controller is bound to the target and kept (setting `dj.deck.midi`) |
| `dj.deck.midi.preset` | `name`: `pioneer400`, or `clear` (Undo learned: the connected controller's own mapping) | The state's `midi` |
| `dj.deck.outputs` | none | `outputs` (`id`, `name`, `default`), `cueDevice` (the headphones', `""` = none), `output` (the main one), `computer` |
| `dj.deck.headphones` | `id` (`""` = none) | As `dj.deck.outputs`. A second sound device for headphones: the CUE buttons send a deck there before the crowd hears it (at the main output's rate) |

The state: `open`, `playingHere` (the deck has the output), `version` (goes up when something shown changes),
`computer` (keyboard hints, the headphones output), `output` (the device), `message` and `messageId` (something to
show for four seconds: Sync needs both songs' beats measured, CUE needs a headphones output, a deck that can't be
loaded), `crossfader`, `sharpCurve`, `curveText` ("Smooth fade", "Sharp fade"), `master`, `cueMix`, `phones`,
`quantize`, `vuL`, `vuR`, `headphones` (one is chosen); `browse` (`selected`, `version`: ask `dj.deck.browse` again
when it changes, `tab`, `listCount`); `midi` (`devices`, `mapping`, `learning`, `learnTarget`, `learnText`: the bar
shown while learning, `bound`: the controls with a binding, while learning, `monitor`: the last 30 messages, "CC 13
ch 1 = 64 → Deck A: Channel fader"); and `decks`, two of: `deck` ("A", "B"), `song` (or `null`), `title` ("Load a
song" when empty), `subtitle` (the artist, "… • loading 42%", why it couldn't load, or what to do), `error`,
`loading`, `rate`, `pos`, `duration` and `loaded` (seconds), `clock` ("1:23") and `remaining` ("-2:10"), `angle`
(the platter's turn in degrees: one turn per 1.8 s of song), `playing`, `cueHeld`, `hotHeld` (−1 or 0–7), `keylock`,
`sync`, `touching`, `bpm` (the song's), `bpmNow`, `bpmText` ("128.0" or "— BPM"), `tempo` (−1 to 1), `tempoText`
("+1.2%"), `range` and `rangeText` ("±8%"), `beat` and `phase` (the beat grid: seconds a beat and one beat's time; 0
when unknown), `cue`, `hot` (eight times in seconds or `null`), `looping`, `loopIn`, `loopOut` (seconds or `null`),
`loopBeats`, `loopText` ("4", "1/2"), `trim`, `eqHi`, `eqMid`, `eqLo`, `filter`, `fader`, `pfl`, `vu`, `waveSteps`,
`wavePerSec`.

A `dj.deck.lights` event (`messages`: `[[status, data1, data2], ...]`) carries what to send back to the controllers
to light their buttons (play, cue, sync, headphone cue, key lock, loops, hot cue pads) whenever that changes.

## Video

Films and episodes play through libmpv. The core asks the server how to play (direct play whenever the file
allows; otherwise the server converts it), reads the file through the app's own HTTP, picks the tracks, tells the
server how it's going, skips intros and finds the next episode. The app gives it somewhere to draw
(`ff_core_video_window`; Android: `FirefinNative.setVideoSurface`) and draws its controls from the state.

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
`client` ("Firefin", "Jellyfin Web", "Sonicwave"), `version`, `kind` (`phone`, `tablet`, `tv`, `browser`,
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
`ff_core_set_sockets` (Android: `SocketBridge`, over OkHttp).

## Updates

The apps update themselves from Firefin's releases on GitHub ([updates.md](updates.md)). The core asks what the
newest release is, downloads this platform's file and checks it; putting it in place is the app's part.

| Command | Params | Result |
|---|---|---|
| `app.update.start` | `selfUpdate` (whether this app can put a download in place itself), `why` (what to say when it can't) | The status, plus `updatedTo` (the version) the first time a newer version than last time runs: say "Updated". The app calls it once it's up; from then on, while `updates.auto` is on, the core checks every six hours (and now, when the last check is older) and downloads what it finds. Calling it again changes `selfUpdate` |
| `app.update.check` | none | The status. Asks GitHub now (asked again within a minute, the same answer). `network` when GitHub can't be reached, `http` when it refuses (asked too often), `parse` when its answer can't be read |
| `app.update.download` | `wait` (default false: answers at once and reports through the event) | The status. Downloads the update the last check found (checking first when there was none), on mobile data too. With `wait`, a failure is the command's error |
| `app.update.status` | none | The status |
| `app.update.offered` | none | The status. The app showed its offer of the newest version: `offer` stays false for it |
| `app.update.discard` | `why` | The status, `failed` with `why`. The app couldn't use the download (it isn't what it should be): it's deleted, and that version isn't downloaded again by itself |

The status (also the `app.update` event):

- `state`: `idle`, `checking`, `downloading` (with `percent` 0–100 and `received` bytes), `ready` (with `file`, the
  downloaded and checked file's path) or `failed` (with `error`, why).
- `current` (this app's version), `latest` (the newest release's, "" before the first check), `available` (it's
  newer than this app), `notes` (what's new, plain text), `size` (bytes), `asset` (this platform's file, "" when the
  release has none), `page` (the release's page on GitHub), `checkedAt` (seconds since 1970).
- `auto` (the setting), `development` (a build made by hand: nothing is offered), `selfUpdate` and `why` (as
  `app.update.start` said), `offer` (show the offer now: an update is ready, or, where the app can't install it, is
  out; true once a version).

How it decides and what it fetches:

- The release comes from `https://api.github.com/repos/dxtchman/Firefin/releases/latest`, asked without a sign-in
  and with only `User-Agent: Firefin/<version>`. Versions are dotted numbers compared number by number (`0.1.10` is
  newer than `0.1.9`); the tag's leading `v` is dropped. A draft, a pre-release or a tag that isn't a plain version
  is never offered, nor anything that isn't newer than `clientVersion`. A version ending in `.0` (a build made by
  hand) is a development build and is never offered anything.
- The file is `Firefin-<version>.apk` on `android`, `Firefin-x86_64.AppImage` on `linux` and `Firefin-mac.zip` on
  `macos`. It's only ever fetched over https from `github.com` or `*.githubusercontent.com`, through the app's
  media reads (`ff_core_set_streams`), into `<dataDir>/updates/<version>/`. A part that's already there is carried
  on from (a `Range` request); a server that sends the whole file anyway starts it again; a connection that drops
  is picked up from where it stopped, a few times.
- It's `ready` only when its SHA-256 is the one the release's `checksums.txt` lists (`<hash>  <file name>` a line).
  A file that doesn't match is deleted (and fetched once more from the start when it had been carried on from an
  earlier part); a release without `checksums.txt` is never downloaded.
- By itself the phone downloads only off mobile data (`music.network` says which); one that's running stops when
  the phone goes onto mobile data and carries on when it's back. `app.update.download` doesn't wait for Wi-Fi.
- Downloads of other versions are deleted when a newer release is found, and a finished one once the app runs that
  version. A `ready` download is checked against its hash again when the app starts.

## Diagnostics

| Command | Params | Result |
|---|---|---|
| `diagnostics.streamCheck` | `url`, `headers` (optional object), `offset` (default 0), `bytes` (default 1 MiB) | `size` (the whole file, -1 when unknown), `read`, `crc32` of what was read, `ms`. Reads the way the players do: on a core thread, through the app's media reads (`ff_core_set_streams`). Also sent as the event `diagnostics.streamCheck`. A server that can't be reached, or answers 404, is `network` |

## Events

The core reports some things without being asked, through `ff_core_set_event_sink` (Android: `FirefinCore.events`).
Each event has a type and JSON data.

| Type | Data | When |
|---|---|---|
| `diagnostics.streamCheck` | as the command's result | A stream check finished |
| `music.sync` | `accountId`, `libraryId`, `done`, `total` | Progress while a music library syncs |
| `music.state` | as `music.state` | Something about playing changed: song, playing or paused, seek, buffering, shuffle, repeat, a blend starting or ending |
| `music.queue` | as `music.queue` | The queue changed |
| `music.error` | `entryId`, `message` | A song couldn't be played (it's skipped) |
| `video.state` | as `video.state` | Something about the video changed: loaded, playing or paused, buffering, tracks, the segment playing, the next episode, the end. Not sent for the position alone |
| `video.error` | `itemId`, `message` | The video couldn't be played |
| `connect.devices` | as `connect.devices` | The other devices changed: what they play, paused or playing, where they are, what they can do |
| `connect.playVideo` | `accountId`, `itemId`, `startMs` | Another device asked this one to play a film or an episode: the app opens its player there |
| `dj.deck.lights` | `messages` | What to send to the DJ controllers to light their buttons (see DJ Deck) |
| `app.update` | as `app.update.status` | Something about updates changed: a check started or ended, a download's percent, an update ready (`offer` says whether to offer it), a failure |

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
the core), `music.settings` (the audio settings), `music.queue` (the saved queue, set by the core), `video.settings` (the playback settings),
`updates.auto` (true or false, default true: check for and download updates by itself). The core keeps its own notes
under `updates.checkedAt`, `updates.release`, `updates.ready`, `updates.offered`, `updates.skipped` and
`updates.ranVersion`.
