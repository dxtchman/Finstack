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
| `GET /sound/vectors`, `POST /sound/text`, `GET /sound/status` | yes | same format; sentence vectors identical to the old ones (cosine 1.0000) |
| `POST /sound/index` | new | maps new songs now (it also runs every night at `index-at`) |
| `POST /karaoke/stems` `{item, soon}`, `GET /karaoke/file/<id>.ogg` | yes | same replies and the same 4-channel Ogg Opus files (the old stems folder is used as it is), byte ranges for seeking |
| `GET /karaoke/status` | yes | what it's working on |
| `/taste/*`, `/lyrics/*`, `/credits/*`, `/karaoke/lyrics` | no | Sonica-only: the Finstack phone doesn't use them |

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

## The models (made once from the old companion's)

`sidecar/tools/export_models.py`, run with the old companion's Python environment, turns its models into ONNX files
in `~/.local/share/finstack-sidecar/models/`:

- `clap2/text.onnx`, `clap2/audio.onnx`, `clap2/r50k_base.tiktoken`: CLAP2's two halves. The Sidecar has its own
  byte-pair tokenizer and the same log-mel front end (periodic Hann 1024, hop 320, HTK mel 128 bins 50–16000 Hz, dB)
  and 16 × 16 patches. The audio half takes exactly 20 s clips (8 × 126 patches), as the indexer always cuts them.
- `roformer/vocals.onnx`: Mel-Band RoFormer between its STFT and inverse STFT (the Sidecar does those: n_fft 2048,
  hop 441). Its attention runs a few bands and a slice of time at a time, which halves the memory it needs.

`sidecar-check <models dir>` compares the C++ side with the reference outputs the export saved (tokens, sentence and
song vectors, patches, one separated chunk); `sidecar-check --library <models> <sound dir copy> <jellyfin.db>
<media folder>` recomputes three songs against the index and writes vectors.bin again into the copy.

## Replacing the old companion

The Sidecar runs as `finstack-sidecar.service` on 127.0.0.1:8097, where the old `jellywave-voice.service` was (the
tunnel and the server's `/jellywave/voice/` path stay as they are). Its settings are in
`~/.config/finstack-sidecar/config.json`: `writer` and `writer-model` (llama-server and its GGUF), `karaoke` (the
stems folder), `jellyfin-db`, `media-from` / `media-to` (Jellyfin's paths and where they are on this PC),
`index-at`. The sound map's files were copied from the old companion; its nightly `jellywave-sound.timer` is off
because the Sidecar maps new songs itself.

Back to the old companion:

```
systemctl --user disable --now finstack-sidecar.service
systemctl --user enable --now jellywave-voice.service jellywave-sound.timer
```

## Measured for the swap (Andy's PC, 6 threads, 2026-12-05)

| | time | memory |
|---|---|---|
| Sentence vectors (`/sound/text`) | 4.3 s the first time (loading), 0.7 s after | about 0.9 GB while loaded, gone after 10 quiet minutes |
| Mapping a song (two 20 s clips) | about 4 s | about 0.7 GB while mapping |
| Rewriting vectors.bin (43,758 songs) | 2.6 s | |
| Separating a song's vocals | about 2 × the song's length (a 3:08 song in 388 s) | about 2.5 GB at the top for one chunk; the model unloads after 5 quiet minutes |
| A DJ line from the writer (Qwen 7B on the graphics card) | 35 s the first time, about 5 s after | llama-server stops after 8 quiet minutes |

The old companion separated vocals on the graphics card in well under a minute. On the CPU new songs take about
twice their length, so the song coming up is asked for early (`soon`), and the about 8,000 songs already separated
are served as they are.
