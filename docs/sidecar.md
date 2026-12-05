# Finstack Sidecar

The program that runs on a PC next to your server and does the heavy work the phone can't: the DJ's voices and
lines, the sound map behind Sonic radio, Sonic Adventure and playlists from a sentence, and later karaoke stems,
lyric timing and credits. The first Sidecar is a Linux PC (Andy's). It replaces the Sonicwave companion
(`jellywave-voice`, a Python service), and Sonicwave support ends once it does everything that one does.

## Goals

- **One native program.** C++20, no Python. One binary plus its models, a systemd user service on Linux, later a
  tray app on desktops.
- **Fast.** A DJ line is ready before the song it introduces starts: lines are made while the song before plays, and
  a short line takes well under a second on a modern CPU. Lines already made come from a cache on disk.
- **Light.** Runs on a 4-core laptop with no graphics card in about 1.5 GB of memory, and uses the graphics card when
  there is one. Nothing big stays loaded when nobody's listening.
- **Sounds good.** Natural voices, evenly loud, no clicks between sentences.
- **Others can run it.** Models download on first run with checksums; no accounts, nothing leaves the machine.
- **The same API.** It answers at the same addresses as the old companion (`<server>/jellywave/voice/...` through the
  same tunnel), so Finstack works the moment it's switched over.

## What it does

| Area | How | Resources |
|---|---|---|
| DJ voices (`/voices`, `/speak`, `/warm`) | Kokoro-82M (Apache-2.0) through ONNX Runtime (MIT), 8-bit model; about 50 built-in voices in American and British English. 24 kHz mono WAV at −16 LUFS; long text said a sentence at a time with short pauses. | CPU, ~350 MB while loaded; unloads after 10 idle minutes |
| Saying words right | Our own English phonemizer: a pronunciation dictionary (Kokoro's own US and UK dictionaries, Apache-2.0) with number, date and abbreviation reading, and letter rules for words it doesn't know. eSpeak NG (GPL) is never linked; it can be used as an optional add-on that's installed separately. | small |
| DJ lines (`/dj/write`) | llama.cpp (MIT) built in, with a small instruct model (Qwen2.5 1.5B or 3B, 4-bit, 1–2 GB): the old companion's rules (every fact checked against what it was given, the song named, short, the phone's own line when in doubt). The graphics card through Vulkan when free. | 1–2 GB while loaded; unloads after 8 idle minutes |
| Sound map (`/sound/vectors`, `/sound/text`, `/sound/status`) | Keeps today's map (256 numbers per song for 42,500 songs, `vectors.bin`). Sentences are turned into the same kind of numbers by the text half of CLAP2, exported once to ONNX and run on the CPU (~30 ms a sentence). New songs are measured nightly by the audio half (the graphics card when there is one; else slowly, paused while the PC is busy). | text half ~150 MB; the nightly pass uses more |
| Library | Jellyfin's own database, read-only (as now), or its API when Sidecar runs on another machine. | — |
| Taste sync (`/taste/events`) | As now: the phone's listening events, kept per Jellyfin user. | — |
| Later | Karaoke stems (Mel-Band RoFormer on ONNX, graphics card recommended), lyric timing, credits. Until then the old companion can keep answering those addresses. | heavy, optional |

## How it stays fast

- Lines are asked for ahead (the phone asks while the song before plays) and the voice warms up when the DJ starts.
- One worker per model; DJ lines always go before anything else, and the nightly passes pause while lines are
  being made, while games run, or while the disk or graphics card are busy.
- Results are cached on disk: lines by voice, voice version and text (oldest dropped above 300 MB), sentence vectors
  by text.
- ONNX Runtime and llama.cpp use at most half the CPU's cores, at a lower priority than everything else on the PC.

## API (compatible with the old companion)

| Address | First release | Notes |
|---|---|---|
| `GET /health` | yes | what's loaded, how busy |
| `GET /voices` | yes | `{"voices": [{"id", "name", "v"}]}`; `v` changes when a voice changes |
| `POST /speak` `{text, voice}` | yes | WAV; at most 900 characters |
| `POST /warm` | yes | loads the voice (and the writer when the DJ is on) |
| `POST /dj/write` | yes | `{line, ai}` exactly as before (`ai` stays the field's name for the phone's sake) |
| `GET /sound/vectors`, `POST /sound/text`, `GET /sound/status` | yes | same format |
| `/taste/events` | yes | same |
| `/karaoke/*`, `/lyrics/*`, `/credits/*` | later | |

The old companion's `/docs` and `/openapi.json` pages aren't kept, and every address checks the Jellyfin sign-in
itself as well as the proxy doing so.

## Running it

- `finstack-sidecar` with its data in `~/.local/share/finstack-sidecar` (models, caches, the sound map) and its
  settings in `~/.config/finstack-sidecar/config.json`.
- Listens on 127.0.0.1:8097, the old companion's port: switching over is stopping `jellywave-voice` and starting
  `finstack-sidecar`. Switching back is the reverse, until Sidecar does everything.
- A small status page at `http://127.0.0.1:8097/` shows what's loaded and what it's doing.

## Order of work

1. The program: HTTP server, config, caches, the status page, `/health`, the systemd unit.
2. Voices: Kokoro through ONNX Runtime, the phonemizer, `/voices`, `/speak`, `/warm`. Compared by ear against the
   old voices on the same lines.
3. DJ lines: llama.cpp, `/dj/write` with the old rules.
4. The sound map: the CLAP2 text half on ONNX, `/sound/*`; then the nightly pass for new songs.
5. Taste sync. Switch Andy's PC over; Finstack uses it for the DJ, Sonic radio, Sonic Adventure and playlists from a
   sentence.
6. Karaoke stems and lyric timing; then the old companion and Sonicwave are retired.

## Installing

`sidecar/install/install.sh` puts the program in `~/.local/bin`, the service in `~/.config/systemd/user`, and with
`--models` fetches Kokoro (kokoro-int8-multi-lang-v1_0 from k2-fsa/sherpa-onnx, 132 MB, only the English files kept) and ONNX Runtime 1.31 (from csukuangfj/onnxruntime-libs, 8 MB; microsoft/onnxruntime's GitHub page is gone) into `~/.local/share/finstack-sidecar/models/kokoro`. The service keeps the
Sidecar under 2.5 GB of memory; the voice model unloads after ten quiet minutes and the line writer after eight.

## Moods

The DJ's mood (`djMood`: normal, hype, chill, sassy, angry, sad, funny) changes the words most: the phone's own lines
have a set for each mood, and `/dj/write` adds the mood to the writer's rules. `/speak` takes `mood` too and nudges the
delivery (pace and loudness), which costs nothing extra. No second voice model is needed for moods.

## Measured (Andy's PC, 6 threads, 2026-12-05)

A first line, model load included: 5 s of speech in 3.1 s. Warm: 9 to 11 s of speech in 2.3 to 2.8 s (about four times
faster than it plays). About 450 MB of memory while the voice is loaded; nothing after ten quiet minutes. Lines said
before come from the disk cache at once.
