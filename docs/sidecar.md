# Firefin Sidecar

The program that runs on a PC next to your server and does the heavy work the phone can't: the DJ's voices and
lines, the sound map behind Sonic radio, Sonic Adventure and playlists from a sentence, and later karaoke stems,
lyric timing and credits. The first Sidecar is a Linux PC (Andy's). It replaces the Sonicwave companion
(`jellywave-voice`, a Python service), and Sonicwave support ends once it does everything that one does.

## Goals

- **One native program.** C++20, no Python. One binary plus its models, a systemd user service on Linux, later a
  tray app on desktops. (One exception for now: the natural voices, Chatterbox on the graphics card, run in a small
  worker the Sidecar starts and stops, with the PyTorch the old companion left on the PC. See "The natural voices".)
- **Fast.** A DJ line is ready before the song it introduces starts: lines are made while the song before plays, and
  a short line takes well under a second on a modern CPU. Lines already made come from a cache on disk.
- **Light.** Runs on a 4-core laptop with no graphics card in about 1.5 GB of memory, and uses the graphics card when
  there is one. Nothing big stays loaded when nobody's listening.
- **Sounds good.** Natural voices, evenly loud, no clicks between sentences.
- **Others can run it.** Models download on first run with checksums; no accounts, nothing leaves the machine.
- **The same API.** It answers at the same addresses as the old companion (`<server>/jellywave/voice/...` through the
  same tunnel), so Firefin works the moment it's switched over.

## What it does

| Area | How | Resources |
|---|---|---|
| DJ voices (`/voices`, `/speak`, `/warm`) | Chatterbox Turbo (MIT) on the graphics card, the old companion's ten narrator voices (cloned from LibriVox readers' clips) and its own; every voice's picker sample in every mood made ahead. Kokoro-82M (Apache-2.0) through ONNX Runtime (MIT), 8-bit, on the CPU, when the card or the model isn't there. 24 kHz mono WAV, levelled per mood; long text in pieces of up to ~320 characters at sentence ends. | Chatterbox: ~3.9 GB of graphics memory and ~1 GB of the PC's while loaded, stopped after 10 quiet minutes (nothing left). Kokoro: CPU, ~350 MB while loaded |
| Saying words right | Our own English phonemizer: a pronunciation dictionary (Kokoro's own US and UK dictionaries, Apache-2.0) with number, date and abbreviation reading, and letter rules for words it doesn't know. eSpeak NG (GPL) is never linked; it can be used as an optional add-on that's installed separately. | small |
| DJ lines (`/dj/write`) | llama.cpp (MIT) built in, with a small instruct model (Qwen2.5 1.5B or 3B, 4-bit, 1–2 GB): the old companion's rules (every fact checked against what it was given, the song named, short, the phone's own line when in doubt). The graphics card through Vulkan when free. | 1–2 GB while loaded; unloads after 8 idle minutes |
| Sound map (`/sound/vectors`, `/sound/text`, `/sound/status`) | Keeps today's map (256 numbers per song for 42,500 songs, `vectors.bin`). Sentences are turned into the same kind of numbers by the text half of CLAP2, exported once to ONNX and run on the CPU (~30 ms a sentence). New songs are measured nightly by the audio half (the graphics card when there is one; else slowly, paused while the PC is busy). | text half ~150 MB; the nightly pass uses more |
| Library | Jellyfin's own database, read-only (as now), or its API when Sidecar runs on another machine. | — |
| Taste sync (`/taste/events`) | As now: the phone's listening events, kept per Jellyfin user. | — |
| Later | Karaoke stems (Mel-Band RoFormer on ONNX, graphics card recommended), lyric timing, credits. Until then the old companion can keep answering those addresses. | heavy, optional |

## How it stays fast

- Lines are asked for ahead (the phone asks while the song before plays) and the voice warms up when the DJ starts:
  the core sends `/warm` before each line goes to the writer, so the voice loads while the line is written, and
  again when a DJ voice picker opens.
- The picker's samples (every voice in every mood, 77 of them) are made ahead, a minute after the Sidecar starts and
  whenever one is missing, and kept in `cache/previews/` (never pruned). The core asks for the lines Sidecar sends in
  `/voices`, so they always match; the apps fetch the samples in view ahead and the core keeps each one it fetched,
  so tapping a voice or a mood plays from the phone.
- One worker per model; DJ lines always go before anything else, and the nightly passes pause while lines are
  being made, while games run, or while the disk or graphics card are busy.
- Results are cached on disk: lines by voice, voice version and text (oldest dropped above 300 MB), sentence vectors
  by text.
- ONNX Runtime and llama.cpp use at most half the CPU's cores, at a lower priority than everything else on the PC.

## API (compatible with the old companion)

| Address | First release | Notes |
|---|---|---|
| `GET /health` | yes | what's loaded, how busy |
| `GET /voices` | yes | `{"voices": [{"id", "name", "v", "engine"}], "samples": {mood: "Hey, I'm {N}…"}, "engine"}`; `v` changes when a voice (or how the moods sound) changes; `samples` are the picker's lines, made ahead |
| `POST /speak` `{text, voice, mood}` | yes | WAV; at most 900 characters. `X-Voice-Engine: chatterbox` or `kokoro`; `X-Voice-Fallback: kokoro` when Kokoro said a Chatterbox voice's line (the core plays it but doesn't keep it) |
| `POST /warm` | yes | starts loading the voice in the background and answers at once |
| `POST /dj/write` | yes | `{line, ai}` exactly as before (`ai` stays the field's name for the phone's sake) |
| `GET /sound/vectors`, `POST /sound/text`, `GET /sound/status` | yes | same format; sentence vectors identical to the old ones (cosine 1.0000) |
| `POST /sound/index` | new | maps new songs now (it also runs every night at `index-at`) |
| `POST /karaoke/stems` `{item, soon}`, `GET /karaoke/file/<id>.ogg` | yes | same replies and the same 4-channel Ogg Opus files (the old stems folder is used as it is), byte ranges for seeking |
| `GET /karaoke/status` | yes | what it's working on |
| `/taste/*`, `/lyrics/*`, `/credits/*`, `/karaoke/lyrics` | no | Sonica-only: the Firefin phone doesn't use them |

The old companion's `/docs` and `/openapi.json` pages aren't kept, and every address checks the Jellyfin sign-in
itself as well as the proxy doing so.

## Running it

- `firefin-sidecar` with its data in `~/.local/share/firefin-sidecar` (models, caches, the sound map) and its
  settings in `~/.config/firefin-sidecar/config.json`.
- Listens on 127.0.0.1:8097, the old companion's port: switching over is stopping `jellywave-voice` and starting
  `firefin-sidecar`. Switching back is the reverse, until Sidecar does everything.
- A small status page at `http://127.0.0.1:8097/` shows what's loaded and what it's doing.

## Order of work

1. The program: HTTP server, config, caches, the status page, `/health`, the systemd unit.
2. Voices: Kokoro through ONNX Runtime, the phonemizer, `/voices`, `/speak`, `/warm`. Compared by ear against the
   old voices on the same lines.
3. DJ lines: llama.cpp, `/dj/write` with the old rules.
4. The sound map: the CLAP2 text half on ONNX, `/sound/*`; then the nightly pass for new songs.
5. Taste sync. Switch Andy's PC over; Firefin uses it for the DJ, Sonic radio, Sonic Adventure and playlists from a
   sentence.
6. Karaoke stems and lyric timing; then the old companion and Sonicwave are retired.

## Installing

`sidecar/install/install.sh` puts the program in `~/.local/bin`, the service in `~/.config/systemd/user`, and with
`--models` fetches Kokoro (kokoro-int8-multi-lang-v1_0 from k2-fsa/sherpa-onnx, 132 MB, only the English files kept) and ONNX Runtime 1.31 (from csukuangfj/onnxruntime-libs, 8 MB; microsoft/onnxruntime's GitHub page is gone) into `~/.local/share/firefin-sidecar/models/kokoro`. The service keeps the
Sidecar under 2.5 GB of memory; the voice model unloads after ten quiet minutes and the line writer after eight.

It also sets up the natural voices from what the old companion left (nothing is downloaded): `worker.py` into
`~/.local/share/firefin-sidecar/chatterbox/`, the narrators' clips into `voices/` (dates kept, so each voice's saved
conditionals in `chatterbox/conds/` are used as they are), the graphics card's tuned kernels into
`chatterbox/miopen/`, and `chatterbox-python`, `chatterbox-model` and `chatterbox-env` (the card's
`HSA_OVERRIDE_GFX_VERSION`, from the old service) into the settings.

From before the rename, a PC with `finstack-sidecar` is switched over by the same script: it stops and switches off
`finstack-sidecar.service`, moves `~/.local/share/finstack-sidecar` and `~/.config/finstack-sidecar` to the
`firefin-sidecar` names (and the settings' paths with them), removes the old program and service, and starts
`firefin-sidecar` if the old one was on. Build first with `-DFIREFIN_ONNXRUNTIME_ROOT` where ONNX Runtime is at the
time (the old folder): the installed program also looks for it in the new one.

## The natural voices

Chatterbox Turbo (by Resemble, MIT): a 350M GPT-2 that turns text into speech tokens, conditioned on a voice's clip,
and a one-step decoder and vocoder that make 24 kHz sound from them. It runs in `sidecar/chatterbox/worker.py`, a
small HTTP server on 127.0.0.1:8099 that the Sidecar starts with the old companion's Python environment (PyTorch for
ROCm), talks to one request at a time, and stops after ten quiet minutes, so nothing of it stays in memory. The
Sidecar does everything around it in C++: the cache, long lines in pieces, trimming and joining, the loudness, the
previews, the fallback.

- **Voices.** One per clip in `~/.local/share/firefin-sidecar/voices/` (`Emma.wav` is "emma"; 5–20 s of one person
  talking; a new clip is a new voice, no restart): the old companion's ten, cloned from LibriVox narrators (Heart:
  Kara Shallenberg, Bella: Elizabeth Klett, Nicole: Kristin Hughes, Michael: Mark F. Smith, Adam: Bob Neufeld,
  Puck: Phil Chenevert, Emma: Ruth Golding, Lily: Cori Samuel, George: David Clarke, Lewis: Peter Yearsley), and the
  model's own ("default", named Chatterbox). Their ids are Kokoro voices' too, so the fallback keeps the name.
- **Loading.** The weights go from the disk straight into the card's memory (the stock loader builds the model in the
  PC's memory first). About 40–55 s from nothing: 20–25 s for Python and PyTorch with the card's runtime, 15–20 s for
  the 2.8 GB of weights, 6 s for the first line (the card's kernels). That's why the samples are made ahead and the
  voice is warmed as the DJ starts and the picker opens.
- **Faster lines.** The GPT-2 runs without the transformers library's per-token overhead: the same weights and
  sampling, a fixed-size cache, the one-token step recorded once as a graph the card replays (about 120 tokens a
  second instead of 70; a token is 40 ms of speech). Checked against the stock model: the same numbers to 2e-5, and
  Whisper hears the same words.
- **Moods.** Turbo has no exaggeration setting (its `generate()` ignores one), but its own style tags work: measured on
  two voices they move the pitch and how much it moves, and they aren't read out. Each mood puts one before the line
  and sets how freely Turbo samples, the pace (stretched before the vocoder, as CosyVoice does, so the pitch stays)
  and the loudness:

  | Mood | Tag | Temperature, top-p | Pace | Loudness |
  |---|---|---|---|---|
  | normal | — | 0.8, 0.95 | 1.0 | −16 LUFS |
  | hype | `[advertisement]` | 0.9, 0.95 | 1.08 | −14 |
  | angry | `[angry]` | 0.85, 0.95 | 1.04 | −14.5 |
  | sassy | `[sarcastic]` | 0.85, 0.95 | 1.02 | −15.5 |
  | funny | `[happy]` | 0.9, 0.95 | 1.04 | −15.5 |
  | chill | `[narration]` | 0.7, 0.9 | 0.94 | −17 |
  | sad | `[sigh]` (a sigh before the line) | 0.7, 0.9 | 0.9 | −18 |

  `kNaturalSound` in `server.cpp` is part of every line's cache key and voice version: raise it when these change.
- **The fallback.** When the worker can't load (the card full or busy, the files missing) or stops, the line is said by
  Kokoro in the voice of the same name ("default" is Heart), tags taken out, and the answer says so
  (`X-Voice-Fallback`); the next try at the card waits two minutes. A line waits at most a minute for the model to
  load. The core doesn't use such a line unless the `djFallback` setting is on (the DJ keeps one voice), and a voice id
  Sidecar doesn't have at all is a 404, never another voice.
- **The card.** About 3.9 GB of its 12 GB at the top, next to the line writer's ~5 GB. The previews aren't made while
  a game runs (Proton, gamescope, Steam), and wait while a DJ line wants the card.
- **ONNX Runtime instead of PyTorch** would make it one program again, but the ONNX Runtime on this PC is a CPU build
  (the card would need a ROCm or MIGraphX build, a download), and the model would need exporting to ONNX first.

## Moods

The DJ's mood (`djMood`: normal, hype, chill, sassy, angry, sad, funny) changes the words most: the phone's own lines
have a set for each mood, and `/dj/write` adds the mood to the writer's rules. `/speak` takes `mood` too and changes the
delivery: with Chatterbox a style tag, how freely it samples, the pace and the loudness (the table above); with
Kokoro the pace and the loudness. No second voice model is needed for moods.

## Measured, Kokoro (Andy's PC, 6 threads, 2026-12-05)

A first line, model load included: 5 s of speech in 3.1 s. Warm: 9 to 11 s of speech in 2.3 to 2.8 s (about four times
faster than it plays). About 450 MB of memory while the voice is loaded; nothing after ten quiet minutes. Lines said
before come from the disk cache at once.

## Measured, Chatterbox and the picker (Andy's PC, RX 6750 XT, 2026-12-06)

The phone reaches the Sidecar through the server: HTTPS to nginx (about 0.25 s with its Jellyfin sign-in check, which
goes down the tunnel too), then the tunnel to the PC (0.08–0.18 s for `/voices`, 0.18–0.2 s for a 190 KB sample).

| | Kokoro before | Now |
|---|---|---|
| A sample in the picker | 3.8 s cold, 1.7–2.3 s warm, made on every first tap | made ahead: 2–3 ms from the Sidecar, fetched ahead and kept by the phone, so a tap plays from the phone |
| A sample not made yet | — | 1.0–1.6 s with the model loaded |
| A DJ line (5–8 s of speech) | 2.0–3.0 s | 1.3–2.0 s (stock Turbo: 5.1 s for a 10 s line) |
| Loading the voice | 1–3 s | 28 s with the files in the PC's cache, 40–55 s from the disk; hidden by the warm-ups and the previews |
| Every sample (11 voices × 7 moods) | — | 110 s, once |
| Memory while loaded | ~450 MB | ~1 GB of the PC's (plus ~0.7 GB of shared libraries) and ~3.9 GB of the card's; nothing after ten quiet minutes |

The model files' pages are dropped from the PC's file cache once the weights are on the card: kept, they counted
against the service's 4 GB memory limit and pushed the Sidecar into swap, and loading took twice as long.

## The models (made once from the old companion's)

`sidecar/tools/export_models.py`, run with the old companion's Python environment, turns its models into ONNX files
in `~/.local/share/firefin-sidecar/models/`:

- `clap2/text.onnx`, `clap2/audio.onnx`, `clap2/r50k_base.tiktoken`: CLAP2's two halves. The Sidecar has its own
  byte-pair tokenizer and the same log-mel front end (periodic Hann 1024, hop 320, HTK mel 128 bins 50–16000 Hz, dB)
  and 16 × 16 patches. The audio half takes exactly 20 s clips (8 × 126 patches), as the indexer always cuts them.
- `roformer/vocals.onnx`: Mel-Band RoFormer between its STFT and inverse STFT (the Sidecar does those: n_fft 2048,
  hop 441). Its attention runs a few bands and a slice of time at a time, which halves the memory it needs.

`sidecar-check <models dir>` compares the C++ side with the reference outputs the export saved (tokens, sentence and
song vectors, patches, one separated chunk); `sidecar-check --library <models> <sound dir copy> <jellyfin.db>
<media folder>` recomputes three songs against the index and writes vectors.bin again into the copy.

## Replacing the old companion

The Sidecar runs as `firefin-sidecar.service` on 127.0.0.1:8097, where the old `jellywave-voice.service` was (the
tunnel and the server's `/jellywave/voice/` path stay as they are). Its settings are in
`~/.config/firefin-sidecar/config.json`: `writer` and `writer-model` (llama-server and its GGUF), `karaoke` (the
stems folder), `jellyfin-db`, `media-from` / `media-to` (Jellyfin's paths and where they are on this PC),
`index-at`, and for the natural voices `chatterbox-python`, `chatterbox-model`, `chatterbox-voices` (default
`~/.local/share/firefin-sidecar/voices`), `chatterbox-env` and `chatterbox-port` (8099). The sound map's files were
copied from the old companion; its nightly `jellywave-sound.timer` is off because the Sidecar maps new songs itself.

Kokoro only (no graphics card): take `chatterbox-python` out of the settings and restart the service
(`systemctl --user restart firefin-sidecar`); the voice list is Kokoro's again and the phone drops the lines it kept.

Back to the old companion:

```
systemctl --user disable --now firefin-sidecar.service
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
