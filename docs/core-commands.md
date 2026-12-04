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

Known keys: `ui.theme` (theme id), `device.id` (set by the core).
