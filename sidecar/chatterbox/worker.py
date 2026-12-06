#!/usr/bin/env python3
"""
The Sidecar's natural voices: Chatterbox Turbo (by Resemble, MIT) on the graphics card, each DJ voice cloned from a
narrator's clip. finstack-sidecar starts this worker when a voice is needed and stops it after ten quiet minutes
(docs/sidecar.md); nothing else talks to it. It listens on 127.0.0.1 only and does one thing at a time.

  GET  /health   {"ok", "loaded", "device", "voices": [{"id", "name", "v"}]}
  POST /load     loads the model and every voice (blocking), then says a short line so the graphics card's kernels
                 are ready before the first real one -> {"ok", "took": {...seconds}}
  POST /speak    {"text", "voice", "temperature", "top_p", "repetition_penalty", "pace", "seed"}
                 -> one piece of a line (up to ~300 characters) as 24 kHz mono float32 samples, little-endian. The
                 Sidecar splits long lines, trims, joins, evens the loudness out and caches.
  POST /quit     exits

Runs with the old companion's Python environment (PyTorch for ROCm and the chatterbox package) and its model files,
read from disk only: the model is opened from its folder, never fetched, and the Sidecar sets HF_HUB_OFFLINE.
"""
import argparse
import gc
import json
import os
import re
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

AUDIO_EXT = {".wav", ".flac", ".mp3", ".ogg", ".m4a"}

args = None
model = None
decoder = None       # FastDecoder, when the graphics card is used
conds = {}           # voice id -> conditionals, on the graphics card
lock = threading.Lock()
torch = None
F = None


def log(msg):
    print(f"chatterbox: {msg}", file=sys.stderr, flush=True)


def voice_files():
    """Every clip in the voices folder: "Emma.wav" is the voice "emma", named Emma."""
    out = {}
    folder = Path(args.voices)
    if folder.is_dir():
        for p in sorted(folder.iterdir()):
            if p.suffix.lower() in AUDIO_EXT and p.is_file():
                vid = re.sub(r"[^a-z0-9]+", "-", p.stem.lower()).strip("-")
                if vid and vid != "default":
                    out[vid] = p
    return out


def voice_list():
    vs = [{"id": "default", "name": "Chatterbox", "v": 0}]
    vs += [{"id": vid, "name": p.stem, "v": int(p.stat().st_mtime)} for vid, p in voice_files().items()]
    return vs


def give_back_memory():
    """What loading left in the PC's memory goes back to it: the weights live on the graphics card."""
    gc.collect()
    try:
        import ctypes
        ctypes.CDLL("libc.so.6").malloc_trim(0)
    except Exception:
        pass


def read_weights(path, dev):
    """A model file straight into the card's memory, then its pages out of the PC's file cache: 2.8 GB of them would
    count against the Sidecar's memory limit and push the rest of the PC (and the Sidecar itself) into swap."""
    from safetensors.torch import load_file
    state = load_file(path, device=dev)
    try:
        fd = os.open(path, os.O_RDONLY)
        try:
            os.posix_fadvise(fd, 0, 0, os.POSIX_FADV_DONTNEED)
        finally:
            os.close(fd)
    except OSError:
        pass
    return state


class FastDecoder:
    """
    T3 (Turbo's GPT-2, which turns the text into speech tokens) without the transformers library's overhead on every
    token: the same weights and the same maths, with a cache of fixed size and the one-token step recorded once as a
    graph that the graphics card replays. About 120 tokens a second instead of 70 on an RX 6750 XT (a token is 40 ms
    of speech). Sampling is transformers' (temperature, top-k, top-p, then the repetition penalty on what's left),
    done on the card so nothing waits for the PC in between.
    """

    def __init__(self, t3, max_len=1600, max_gen=1000, top_k=1000):
        tf = t3.tfmr
        cfg = tf.config
        self.t3 = t3
        self.L, self.H, self.E = cfg.n_layer, cfg.n_head, cfg.n_embd
        self.Dh = self.E // self.H
        self.max = max_len
        self.max_gen = max_gen
        self.top_k = top_k
        self.eps = cfg.layer_norm_epsilon
        dev = t3.speech_head.weight.device
        self.dev = dev
        self.blocks = [(b.ln_1.weight, b.ln_1.bias, b.attn.c_attn.weight, b.attn.c_attn.bias, b.attn.c_proj.weight,
                        b.attn.c_proj.bias, b.ln_2.weight, b.ln_2.bias, b.mlp.c_fc.weight, b.mlp.c_fc.bias,
                        b.mlp.c_proj.weight, b.mlp.c_proj.bias) for b in tf.h]
        self.wpe = tf.wpe.weight
        self.lnf = (tf.ln_f.weight, tf.ln_f.bias)
        self.semb = t3.speech_emb.weight
        self.head_w, self.head_b = t3.speech_head.weight, t3.speech_head.bias
        self.V = self.head_w.shape[0]
        self.stop = t3.hp.stop_speech_token
        self.start = t3.hp.start_speech_token
        self.k = torch.zeros(self.L, self.H, max_len, self.Dh, device=dev)
        self.v = torch.zeros(self.L, self.H, max_len, self.Dh, device=dev)
        self.ar = torch.arange(max_len, device=dev)
        # The step's inputs and outputs, at fixed places for the graph.
        self.tok = torch.zeros(1, 1, dtype=torch.long, device=dev)
        self.pos = torch.zeros(1, dtype=torch.long, device=dev)
        self.n = torch.zeros(1, dtype=torch.long, device=dev)
        self.seen = torch.zeros(1, self.V, dtype=torch.bool, device=dev)
        self.gen = torch.zeros(1, max_gen, dtype=torch.long, device=dev)
        self.temp = torch.ones(1, device=dev)
        self.top_p = torch.ones(1, device=dev)
        self.rep = torch.ones(1, device=dev)
        self.graph = None
        self.use_graph = True

    def layers(self, x, pos, T, mask):
        """GPT-2's blocks over x (1, T, E) at the positions pos (T of them); mask (T, max): who may look at whom."""
        H, Dh, E = self.H, self.Dh, self.E
        for l, (l1w, l1b, aw, ab, pw, pb, l2w, l2b, fw, fb, mw, mb) in enumerate(self.blocks):
            h = F.layer_norm(x, (E,), l1w, l1b, self.eps)
            q, k, v = torch.addmm(ab, h.view(T, E), aw).split(E, dim=-1)
            self.k[l].index_copy_(1, pos, k.view(T, H, Dh).transpose(0, 1))
            self.v[l].index_copy_(1, pos, v.view(T, H, Dh).transpose(0, 1))
            s = torch.matmul(q.view(T, H, Dh).transpose(0, 1), self.k[l].transpose(1, 2)) * (Dh ** -0.5)
            a = torch.matmul(torch.softmax(s.masked_fill(~mask, float("-inf")), dim=-1), self.v[l])
            x = x + torch.addmm(pb, a.transpose(0, 1).reshape(T, E), pw).view(1, T, E)
            h = F.layer_norm(x, (E,), l2w, l2b, self.eps)
            h = F.gelu(torch.addmm(fb, h.view(T, E), fw), approximate="tanh")
            x = x + torch.addmm(mb, h, mw).view(1, T, E)
        return F.layer_norm(x, (E,), self.lnf[0], self.lnf[1], self.eps)

    def sample(self, x_last):
        logits = F.linear(x_last, self.head_w, self.head_b).float() / self.temp
        vals, idx = torch.topk(logits, self.top_k, dim=-1)
        probs = torch.softmax(vals, dim=-1)
        keep = (probs.cumsum(-1) - probs) < self.top_p
        pen = self.seen.gather(1, idx)
        vals = torch.where(pen, torch.where(vals < 0, vals * self.rep, vals / self.rep), vals)
        vals = vals.masked_fill(~keep, float("-inf"))
        return idx.gather(1, torch.multinomial(torch.softmax(vals, dim=-1), 1))

    def step(self):
        x = F.embedding(self.tok, self.semb) + self.wpe.index_select(0, self.pos).unsqueeze(0)
        x = self.layers(x, self.pos, 1, (self.ar <= self.pos).view(1, 1, self.max))
        tok = self.sample(x.view(1, self.E))
        self.gen.index_copy_(1, self.n, tok)
        self.seen.scatter_(1, tok, True)
        self.tok.copy_(tok)
        self.pos.add_(1)
        self.n.add_(1)

    def begin(self, first, T0):
        self.seen.zero_()
        self.seen.scatter_(1, first, True)
        self.gen.zero_()
        self.gen[:, 0:1] = first
        self.tok.copy_(first)
        self.pos.fill_(T0)
        self.n.fill_(1)

    def capture(self):
        s = torch.cuda.Stream()
        s.wait_stream(torch.cuda.current_stream())
        with torch.cuda.stream(s):
            for _ in range(3):
                self.step()
        torch.cuda.current_stream().wait_stream(s)
        g = torch.cuda.CUDAGraph()
        with torch.cuda.graph(g):
            self.step()
        self.graph = g

    def generate(self, embeds, temperature, top_p, repetition_penalty, check_every=16):
        """The speech tokens for the conditioning and text in embeds (1, T0, E); None when it doesn't fit."""
        T0 = embeds.shape[1]
        max_gen = min(self.max_gen, self.max - T0 - 1)
        if max_gen < 100:
            return None
        self.temp.fill_(temperature)
        self.top_p.fill_(top_p)
        self.rep.fill_(repetition_penalty)
        pos0 = torch.arange(T0, device=self.dev)
        x = self.layers(embeds + self.wpe[:T0].unsqueeze(0), pos0, T0, self.ar.view(1, -1) <= pos0.view(-1, 1))
        self.seen.zero_()
        self.seen[0, self.start] = True  # transformers penalises the start token for the first draw only
        first = self.sample(x[:, -1, :])
        if int(first) == self.stop:
            return torch.zeros(1, 0, dtype=torch.long, device=self.dev)
        self.begin(first, T0)
        if self.use_graph and self.graph is None and self.dev.type == "cuda":
            try:
                self.capture()
            except Exception as e:
                log(f"no graph, a token at a time: {e!r}")
                self.use_graph = False
                self.graph = None
            self.begin(first, T0)  # capturing ran the step a few times
        n = 1
        while n < max_gen:
            if self.graph is not None:
                self.graph.replay()
            else:
                self.step()
            n += 1
            if n % check_every == 0 and bool((self.gen[0, n - check_every:n] == self.stop).any()):
                break
        g = self.gen[0, :n]
        hit = (g == self.stop).nonzero()
        if hit.numel():
            g = g[:hit[0, 0]]
        return g.unsqueeze(0).clone()


def load():
    """Chatterbox Turbo straight onto the graphics card: the weights are read from disk into its memory, not first
    into the PC's (the stock loader builds every part in the PC's memory and copies it over)."""
    global model, decoder, torch, F
    if model is not None:
        return None
    t = time.time()
    import torch as _torch
    import torch.nn.functional as _F
    torch, F = _torch, _F
    from transformers import AutoTokenizer
    from chatterbox.tts_turbo import ChatterboxTurboTTS, Conditionals
    from chatterbox.models.t3 import T3
    from chatterbox.models.t3.modules.t3_config import T3Config
    from chatterbox.models.s3gen import S3Gen
    from chatterbox.models.voice_encoder import VoiceEncoder

    dev = args.device
    if dev == "cuda" and not torch.cuda.is_available():
        raise RuntimeError("PyTorch can't use the graphics card")
    ckpt = Path(args.model)
    imported = time.time() - t
    with torch.device(dev):
        ve = VoiceEncoder()
        ve.load_state_dict(read_weights(ckpt / "ve.safetensors", dev))
        ve.to(dev).eval()

        hp = T3Config(text_tokens_dict_size=50276)  # Turbo's settings, as ChatterboxTurboTTS.from_local has them
        hp.llama_config_name = "GPT2_medium"
        hp.speech_tokens_dict_size = 6563
        hp.input_pos_emb = None
        hp.speech_cond_prompt_len = 375
        hp.use_perceiver_resampler = False
        hp.emotion_adv = False
        t3 = T3(hp)
        state = read_weights(ckpt / "t3_turbo_v1.safetensors", dev)
        if "model" in state.keys():
            state = state["model"][0]
        t3.load_state_dict(state)
        del state
        del t3.tfmr.wte
        t3.to(dev).eval()

        s3gen = S3Gen(meanflow=True)
        s3gen.load_state_dict(read_weights(ckpt / "s3gen_meanflow.safetensors", dev), strict=True)
        s3gen.to(dev).eval()

    tokenizer = AutoTokenizer.from_pretrained(ckpt)
    if tokenizer.pad_token is None:
        tokenizer.pad_token = tokenizer.eos_token
    builtin = Conditionals.load(ckpt / "conds.pt", map_location=dev).to(dev) if (ckpt / "conds.pt").exists() else None
    m = ChatterboxTurboTTS(t3, s3gen, ve, tokenizer, dev, conds=builtin)
    if builtin is not None:
        conds["default"] = builtin
    model = m
    if dev == "cuda":
        decoder = FastDecoder(t3)
    give_back_memory()
    loaded = time.time() - t
    for vid in voice_files():
        try:
            use_voice(m, vid)
        except Exception as e:
            log(f"voice {vid}: {e!r}")
    voices = time.time() - t
    # The first line sets up the graphics card's kernels (several seconds): now, not on a DJ line.
    say("Okay, let's go.", "default" if builtin is not None else next(iter(voice_files()), "default"))
    give_back_memory()
    total = time.time() - t
    took = {"libraries": round(imported, 2), "model": round(loaded - imported, 2), "voices": round(voices - loaded, 2),
            "first": round(total - voices, 2), "total": round(total, 2)}
    log(f"loaded: {took}")
    return took


def use_voice(m, vid):
    """A voice's conditionals: made from its clip once, then kept on disk under the clip's date."""
    if vid in conds:
        m.conds = conds[vid]
        return
    path = voice_files().get(vid)
    if path is None:
        raise KeyError(vid)
    from chatterbox.tts_turbo import Conditionals

    folder = Path(args.conds)
    folder.mkdir(parents=True, exist_ok=True)
    saved = folder / f"{vid}-{int(path.stat().st_mtime)}.pt"
    if saved.exists():
        c = Conditionals.load(saved, map_location=m.device).to(m.device)
    else:
        m.prepare_conditionals(str(path))
        c = m.conds
        for old in folder.glob(f"{vid}-*.pt"):
            old.unlink(missing_ok=True)
        c.save(saved)
    conds[vid] = c
    m.conds = c


def say(text, vid, temperature=0.8, top_p=0.95, repetition_penalty=1.2, pace=1.0, seed=None):
    """
    One piece of a line in a voice: Turbo's own generate(), with two changes. The speech tokens come from the
    FastDecoder (the same model and sampling, faster), and the pace is set the way CosyVoice (whose decoder Turbo
    uses) does it: the spoken features are stretched in time before the vocoder makes sound from them, so the voice
    talks faster or slower and its pitch stays where it is. Turbo has no exaggeration setting (it ignores one);
    a mood's tag in the text ([happy], [sarcastic], [sigh]...) does that job.
    """
    import numpy as np
    from chatterbox.tts_turbo import punc_norm
    from chatterbox.models.s3gen.const import S3GEN_SIL

    m = model
    use_voice(m, vid)
    if seed is not None:
        torch.manual_seed(int(seed) & 0x7FFFFFFF)
    tokens = m.tokenizer(punc_norm(text), return_tensors="pt", padding=True, truncation=True).input_ids.to(m.device)
    with torch.inference_mode():
        speech = None
        if decoder is not None:
            start = m.t3.hp.start_speech_token * torch.ones_like(tokens[:, :1])
            embeds, _ = m.t3.prepare_input_embeds(t3_cond=m.conds.t3, text_tokens=tokens, speech_tokens=start,
                                                  cfg_weight=0.0)
            speech = decoder.generate(embeds, temperature, top_p, repetition_penalty)
        if speech is None:
            speech = m.t3.inference_turbo(t3_cond=m.conds.t3, text_tokens=tokens, temperature=temperature, top_k=1000,
                                          top_p=top_p, repetition_penalty=repetition_penalty)
        speech = speech[speech < 6561].to(m.device)
        speech = torch.cat([speech, torch.tensor([S3GEN_SIL] * 3, dtype=torch.long, device=m.device)])
        mels = m.s3gen.flow_inference(speech, ref_dict=m.conds.gen, n_cfm_timesteps=2, finalize=True)
        mels = mels.to(dtype=m.s3gen.dtype)
        if abs(pace - 1.0) > 0.01:
            mels = F.interpolate(mels, size=max(1, int(round(mels.shape[2] / pace))), mode="linear", align_corners=False)
        wav, _ = m.s3gen.hift_inference(mels, None)
        wav[:, :len(m.s3gen.trim_fade)] *= m.s3gen.trim_fade
    wav = wav.squeeze(0).detach().cpu().numpy()
    wav = m.watermarker.apply_watermark(wav, sample_rate=m.sr)
    return np.asarray(wav, dtype=np.float32)


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def reply(self, code, body, kind="application/json"):
        if isinstance(body, (dict, list)):
            body = json.dumps(body).encode()
        elif isinstance(body, str):
            body = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return json.loads(self.rfile.read(n) or b"{}") if n else {}

    def do_GET(self):
        if self.path == "/health":
            self.reply(200, {"ok": True, "loaded": model is not None, "device": args.device, "voices": voice_list()})
        else:
            self.reply(404, {"detail": "not here"})

    def do_POST(self):
        try:
            if self.path == "/load":
                with lock:
                    took = load()
                self.reply(200, {"ok": True, "took": took or {}})
            elif self.path == "/speak":
                b = self.body()
                text = " ".join(str(b.get("text", "")).split())
                vid = str(b.get("voice", "default"))
                if not text:
                    return self.reply(422, {"detail": "no text"})
                if vid != "default" and vid not in voice_files():
                    return self.reply(404, {"detail": "no such voice"})
                with lock:
                    load()
                    t = time.time()
                    wav = say(text, vid, float(b.get("temperature", 0.8)), float(b.get("top_p", 0.95)),
                              float(b.get("repetition_penalty", 1.2)), float(b.get("pace", 1.0)), b.get("seed"))
                    log(f"{len(text)} characters as {vid} in {time.time() - t:.2f}s ({wav.size / model.sr:.1f}s)")
                self.reply(200, wav.tobytes(), "application/octet-stream")
            elif self.path == "/quit":
                self.reply(200, {"ok": True})
                threading.Thread(target=lambda: (time.sleep(0.2), os._exit(0)), daemon=True).start()
            else:
                self.reply(404, {"detail": "not here"})
        except Exception as e:
            log(f"{self.path}: {e!r}")
            self.reply(503, {"detail": f"{type(e).__name__}: {e}"})


def main():
    global args
    p = argparse.ArgumentParser()
    p.add_argument("--port", type=int, default=8099)
    p.add_argument("--model", required=True, help="Chatterbox Turbo's folder (t3_turbo_v1.safetensors and the rest)")
    p.add_argument("--voices", required=True, help="the narrators' clips, one per voice")
    p.add_argument("--conds", required=True, help="where each voice's conditionals are kept")
    p.add_argument("--device", default="cuda")
    p.add_argument("--parent", type=int, default=0, help="the Sidecar's process: when it's gone, so is this")
    args = p.parse_args()
    if args.parent:
        def watch():
            while os.getppid() == args.parent:
                time.sleep(2)
            log("the Sidecar is gone: stopping")
            os._exit(0)
        threading.Thread(target=watch, daemon=True).start()
    server = HTTPServer(("127.0.0.1", args.port), Handler)
    log(f"listening on 127.0.0.1:{args.port}")
    server.serve_forever()


if __name__ == "__main__":
    main()
