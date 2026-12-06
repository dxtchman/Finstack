# The desktop apps' look (Linux and Mac)

The Linux app (Qt Quick, `apps/linux`) and the Mac app (SwiftUI, `apps/apple/mac`) look and work the same, and both
look like the phone in its default **Glass** theme (`themes/glass.json`, `apps/android/.../ui/Glass.kt`). Where the
phone and this page disagree, the phone wins. A wider window gets more columns and bigger art, never a different
layout.

## The material: liquid glass

After Apple's Liquid Glass. Three kinds, all with the same edge:

| Kind | Where | Fill |
|---|---|---|
| **Floating glass** | things floating over the page: the tab bar, the mini player, menus, the scrubber's bubble | what's behind it, blurred (radius ≈ 18 px, menus 26), under `surface` #1A1D27 at 18 % (menus 30 %; the mini player `surface high` #262A36 at 18 %) |
| **Glass card** | things lying on the page: chips, header buttons, search field, back button, cards | white at 7 % |
| **Lens** | the chosen item inside glass (a chip, a tab while dragging, Done) | white at 16 % |

**The edge**, drawn over every kind, inside the shape:
- a sheen: a vertical gradient over the whole shape, white 10 % at the top → white 1.5 % at 45 % → black 6 % at the bottom (all × strength);
- a 1 px rim: a linear gradient across the shape from the top-left corner to the bottom-right: white 60 % → 10 % (at 28 %) → 6 % (at 72 %) → 30 % at the far end (× strength).
- Strength: floating glass 1, glass card 0.8, lens 1.2, slider knob 1.4.

Floating glass also has a soft shadow (≈ 18 px blur, black 50 %). Pressed controls shrink to 93 % and spring back
(damped spring, slightly bouncy). On macOS 26 the Mac app uses the system's own `glassEffect` for floating glass
(and keeps the rim and sheen); before 26, `.ultraThinMaterial` plus the edge.

## Colours and type

Glass theme: text #F5F5F7, dim text #A8ACB8, surface #1A1D27, surface high #262A36, accent #F5F5F7 (white: the
chosen thing is brighter, not coloured), on-accent #111111, play button #F5F5F7 on #111111, error #FF6B6B.
Radii: cards 22 px, buttons and bars fully round (capsules), covers 22 px (small covers under 80 px: 6 px).

Type (Material's scale, as the phone): page title 32 px bold, tracking −0.6; title large 22 bold; title medium 16
medium weight (row headings); body large 16; body medium 14; body small 12; label large 14; label medium 12; label small 11.
The Mac uses the system font (SF Pro); Linux uses the system sans.

## The backdrop

Under everything, drawn once: base #06060B, a vertical gradient top → #0A0812 → #06060B → bottom, a radial glow of
the first glow colour at 16 % centred at (15 % width, −2 % height) with radius 1.1 × width, and the second at 12 %
centred at (90 % width, 102 % height), radius 1.1 × width.

| Backdrop | top | bottom | glow 1 | glow 2 |
|---|---|---|---|---|
| Jellyfin (default) | #1A0F2E | #07101E | #AA5CC3 | #00A4DC |
| Midnight | #050505 | #020202 | none | none |
| Aurora | #06231F | #040B0E | #2EE6A8 | #3A7BFF |
| Sunset | #2A0C1E | #0C0608 | #FF5F8F | #FFA14A |
| Ocean | #071A33 | #03070F | #2F8BFF | #00D2E0 |
| Now playing | the playing song's cover, 1.6 × scale, blurred 80 px, under black 45 % → 75 % | | | |

## The window

Top to bottom, as the phone's tab layout:

1. **Header** (padding 12 left, 8 right, 12 top, 8 bottom): the tab's title, large and bold, with a small ⌄ after it;
   clicking it opens a glass menu of the tabs. On the right, round glass-card buttons, 42 px, icon 21 px: **Stats**
   (a bar chart, on Music only), **Refresh** (a spinner in its place while refreshing) and the tab's **Settings**
   (gear), far right.
2. **Search field**: a glass card capsule (radius 22, white 6 %, border white 14 %, focused 9 % with a white border),
   a search icon on the left, a clear × when there's text. Placeholder "Search films, shows and people" on Media,
   "Search your music" on Music. Side padding 16.
3. **Section chips**: a sideways row of capsule chips, 8 px apart, padding 14 × 8 (small chips 12 × 6). Chosen: lens,
   semibold; others: glass card. Media: Home, then each film/show library by name. Music: For You, Songs, Albums,
   Artists, Playlists, Genres, Local, Radio. Songs adds small chips: All, Favorites, Recently added, Recently
   played, Most played, Shuffle all.
4. **The section's page** (scrolls under what floats).
5. **Floating at the bottom, centred**: the **mini player** (while music plays) above the **tab bar**. Both are
   floating-glass capsules of the same width (on the desktop up to 460 px, centred) and height (62 px; 50 px while
   scrolled down, when the tab bar shows icons only). The tab bar: Media (TV icon), Music (note), Profile (person);
   chosen tab full white and semibold, others white 62 %; labels 10.5 px under 24 px icons.
   Pages leave room at their bottom for these (≈ 120 px, + 72 px while the mini player shows).

**Settings pages** (a tab's gear) and **Stats**: the header keeps the title exactly where the tab's title was
("Media" stays, "Settings" follows it) and puts Back far right, exactly where the gear is.

**Stats** (`Stats.kt`): Week / Month / Year / All time chips (Month first), the period and how it compares, tiles
(Minutes, Plays, Artists), the listening personality, top songs (rank, cover, plays), top artists and albums (rows of
rounded squares), top genres (bars in the genre's colours), over time and when you listen (bars, the peak in full
white), streaks and the biggest day; then **Your taste profile**: the first-run picks, genres and artists with their
share, Lately, You might like (with why), through the day, what counts for and against, Left out (Allow / Unblock),
where it was learned and how it works. For You's "Your taste profile" opens Stats at that section.

**Where you were** comes back at the next start: the tab, its section and the page on top when it can be opened
again from its ids (album, artist, playlist, genre, library, details, settings, Stats); the desktop apps keep it in
the core setting `ui.place`.

**Pages opened over the tabs** (an album, an artist, a film's details, a library, the queue): a back button (a round
glass card, 40 px) and a bold title, over the same backdrop; the mini player stays at the bottom. Escape goes back.

## Media

**Home**: the spotlight, the Quick movie box, then rows.
- **Spotlight**: a carousel of wide art (backdrop images), cards with radius 22 and a shadow, turning every 7 s.
  On the desktop the card is about 2.4 : 1 (max ≈ 440 px tall); the phone's is 1.2 : 1. Over the art a gradient
  (clear → black 10 % at 45 % → black 85 %), and at the bottom left: the logo (58 px tall, or the name in bold),
  a meta line (year · rating · runtime "1h 52m" · Series · ★ 7.4) at white 80 %, two lines of overview at white 75 %,
  then **Play/Resume** (white capsule, black text) and **More** (white 18 % capsule with a white 25 % border). Dots
  under it: the current one 18 × 6, the others 6 × 6.
- **Quick movie**: the chat box from the phone (`MediaTaste.kt`, `QuickMovieCard`): one answer at a time, "Another
  one" with a refresh icon.
- **Spotlight Play** plays a film; for a show it opens the show's page.
- **Rows**: a heading (title medium, padding 16/20/10), then a sideways row, 12 px apart: posters 2 : 3
  (phone 120 px wide, desktop ≈ 160) or wide cards 16 : 9 (phone 260, desktop ≈ 300) for Continue watching and Next
  up. Under each card the title (body medium) and a dim subtitle (body small). Progress: a 3 px line along the
  bottom of the art (black 45 % track, accent fill). Watched: a 22 px accent circle with a tick, top right; unwatched
  episodes: a count in an accent capsule.

**A library** (a chip): filter chips (8 px corners, a fine grey outline when off, white with a tick and dark text when
on: Unwatched, Favourites, Genre) and the sort (an icon button) on one line, "N items", then a grid of posters (adaptive columns, min
108 px on the phone, ≈ 150 on the desktop), 10 px across and 14 down, loading more near the end, with the glass
letter scrubber down the right edge (`MusicLibrary.kt`, `LetterScrubber`).

## Music

- **For You**: the DJ card first (`DjCard`): one card in the theme's own `gradients.dj` colours (diagonal; under the
  glass rim, 82 % in Glass), white text, a round headphones icon, "DJ" / "DJ is on", Start / Stop on the right, and
  under them the ask-the-DJ box ("Describe a playlist") with Make; "Made by the DJ" follows as a row. Then rows of
  mix cards (`ForYou.kt`, `MixCard`): a 2 × 2 grid of the mix's covers with its name (genre mixes are gradient cards
  in the genre's colours); the Sonic Adventure card.
- **Genres**: "Artists for you" first (a row of rounded squares with the name and why, "New set at 4 PM"), then the
  genre tiles, each with its artist's picture tilted 22° in the bottom-right corner, partly off the tile
  (`music.genreArtists`: a new set every four hours).
- **Songs, Albums, Artists**: grids of square covers (adaptive, min 150 phone / ≈ 170 desktop, 12–14 across, 16
  down); under each the name (body medium) and a dim line (album: artist · year; song: artists); artists are rounded
  squares too (only the artist page's photo is round). A
  count line above ("1,234 albums"). Songs: the playing one in semibold. The letter scrubber on the right.
- **Playlists, Genres, Local, Radio** as on the phone (genre tiles: a diagonal gradient in the genre's colours).
- **Song rows** (album and playlist pages): 44 px cover (or the track number), title (body large), dim
  "artist · album", the time, a ⋮ menu (glass menu).
- **Album and artist pages**: the big cover, title, artist and year, **Play** (white capsule) and **Shuffle**
  (glass-card capsule), the songs.

## Playing

- **Mini player**: a round cover filling the height, title (semibold) and artists (dim), play/pause and next;
  a 2 px progress line along the bottom, inset 28 px from the round ends. Click opens Now playing.
- **Now playing**: the phone's (`NowPlaying.kt`), always over its own backdrop: the cover at 1.8 × scale, blurred,
  under black 30 → 55 → 82 %. The cover is a spinning record with a visualizer ring; the title in the cover's colours
  (`music.palette`), artists and album; the seek bar is the song's waveform when the analyzer has one, else the glass
  slider (7 px track at white 10 % with the edge, fill accent 55 → 95 %, a 26 px white knob with the edge that grows
  18 % while held); times; the controls (shuffle, previous, play/pause in a large lens circle of glass with a white
  icon, next, repeat with "hold" under it: hold, or right-click on the desktop, for the radios, each with its icon);
  then Lyrics, Sound, Sleep, Speed, Automix and Queue.
- Films and shows play in their own window.

## Profile

The phone's Profile tab: the servers and accounts (Sign out asks first, Add a server), every theme from the core's
theme list as solid surface rows with a small preview, the one in use with a 2 px accent border (the desktop apps
draw Glass only), the backdrop picker (tiles of glass, three across, each a live preview of its backdrop with its
name under; the chosen one is the lens with a white tick), and your name. The DJ's voice and mood are in Music's Settings page,
as on the phone.

At the foot, after About, **Updates** ([updates.md](updates.md)) on a glass card: "Firefin 0.1.N" (body large), a
line in dim body small saying how things stand (in the error colour when something failed), a thin glass bar with a
white fill while a download runs, then the buttons: the white capsule for what there is to do (**Restart to update**,
or **Download** where the app can't replace itself) and a glass capsule **Check for updates**; under them the
**Update automatically** switch, and what's new in the version that's out (title small, then the notes in dim body
small, 14 lines at most). When a version becomes ready in the background it's offered once, in a floating glass
capsule at the top of the window: a down arrow, "Firefin 0.1.N is ready", the white **Restart to update** and a
plain **Later**; it goes by itself after half a minute.

Settings choices are a dropdown on the phone; the desktop apps use the glass menu. Season chips on a show's page are
solid (white when chosen, surface high otherwise).
