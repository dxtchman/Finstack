# Themes

A Finstack theme is one JSON file. Every platform reads the same file, so a theme looks the same on a phone, a
computer and a TV. Themes change layout and motion as well as colours: Cinema has a full-bleed hero and a solid
bar, Glass has a frosted floating bar, Wave has gradients and glow.

The built-in themes are `cinema.json`, `glass.json` and `wave.json`. They are compiled into the core, which
also checks theme files people make or import (`themes.validate`).

## Format (schema 1)

| Key | Type | Meaning |
|---|---|---|
| `schema` | number | Always `1` for this format |
| `id` | string | Lowercase letters, digits and `-`; unique |
| `name` | string | Shown in the theme picker |
| `tagline` | string | One line under the name |
| `colors` | object | Every key below is required, as `#RRGGBB` or `#AARRGGBB` |
| `gradients` | object | Optional `accent`, `background` and `dj` (the For You DJ card), each `{"colors": [...], "stops": [...]}` |
| `typography` | object | `headingWeight` (100–900), `headingTracking` (letter spacing in sp/pt) |
| `shape` | object | `cardRadius`, `buttonRadius`, `barRadius` in dp/pt (999 = fully round) |
| `layout` | object | See below |
| `effects` | object | `glass` (frosted panels), `glow` (soft light around focused items), `hoverScale` (1.0–1.2) |

### Colours

| Key | Used for |
|---|---|
| `background` | Behind everything |
| `surface` | Cards, sheets, the bottom bar |
| `surfaceHigh` | Pressed and selected surfaces, text fields |
| `text` | Main text and icons |
| `textDim` | Secondary text, unselected icons |
| `accent` | Selection, progress, links |
| `onAccent` | Text and icons on the accent |
| `playButton`, `onPlayButton` | The main Play button and its icon |
| `error` | Error messages |

### Layout

| Key | Values | Meaning |
|---|---|---|
| `hero` | `fullBleed`, `carousel`, `banner` | How the top of a home screen opens |
| `nav` | `topBar`, `pillBar`, `rail` | Navigation on wide screens (tablets, computers, TVs); phones always use the bottom bar |
| `bar` | `solid`, `floating` | The phone bottom bar: edge to edge, or a floating rounded bar |
| `landscapeRows` | boolean | "Recently added" rows as 16:9 tiles instead of posters |
| `titlesOnCards` | boolean | Titles printed on the artwork |

Per-tab themes (Phase 2) are a setting that picks a theme id for each tab; the files stay the same.
