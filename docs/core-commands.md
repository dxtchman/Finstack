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

Server kinds: `jellyfin`, `emby`, `plex`, `silo`, `navidrome`, `audiobookshelf`, `unknown`. Phase 0 signs in to
Jellyfin and Silo; discovery also recognises Emby, Plex, Navidrome/Subsonic and Audiobookshelf, so the app can
say what it found.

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
| `home.rows` | `tab` (default `movies_tv`), `limit` (default 16) | `rows` (`id`, `accountId`, `title`, `style`: `wide` or `poster`, `items`), `stale`, `errors`. Movies/TV has Continue watching, Next up, then Latest in each library; empty rows are left out. With several servers each title ends " · server name". When every server fails, last time's rows come back with `stale` true |
| `items.list` | `accountId`; optional `parentId`, `types`, `recursive` (default true), `sortBy` (default `name`), `descending`, `played` (true / false / absent), `favorite`, `resumable`, `genres`, `years`, `search`, `startsWith` (a letter, or `#` for digits and symbols), `personId`, `artistId`, `albumId`, `ids`, `start`, `limit` (1–500, default 100) | `items`, `total`, `start`. With a library as `parentId` and no `types`, lists what that library is browsed by (movies, shows, collections...); mixed folders are browsed one level at a time. `types: ["person"]` lists people |
| `items.get` | `accountId`, `id` | One item with details |
| `items.similar` | `accountId`, `id`, `limit` (default 12) | `items` |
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
the core).
