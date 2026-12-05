"""
Makes the Sidecar's models from the ones the old PC companion used (run once, with its Python environment):

  CLAP2 (laion/clap2-large-audioxl-s1B): the text half and the audio half as ONNX, the tokenizer's file, and
  reference outputs the C++ side is checked against.
  Mel-Band RoFormer (Kimberley Jensen's vocals model): the network between the STFT and the inverse STFT as ONNX;
  the Sidecar does the transforms itself.

  python -I export_models.py <companion dir> <sidecar data dir> [clap|roformer|all]
"""
import json
import os
import shutil
import sys
from pathlib import Path

import numpy as np
import torch

torch.set_grad_enabled(False)
torch.set_num_threads(4)

# This torch's ONNX exporter has no RMSNorm: the same maths written out, for the export.
import torch.nn.functional as F


def _rms_norm(x, normalized_shape, weight=None, eps=None):
    if eps is None:
        eps = torch.finfo(x.dtype).eps
    dims = tuple(range(-len(normalized_shape), 0))
    y = x * torch.rsqrt(x.pow(2).mean(dims, keepdim=True) + eps)
    return y * weight if weight is not None else y


F.rms_norm = _rms_norm
torch.rms_norm = _rms_norm

src = Path(sys.argv[1]).expanduser()
out = Path(sys.argv[2]).expanduser() / "models"
what = sys.argv[3] if len(sys.argv) > 3 else "all"


def clap():
    os.environ.setdefault("HF_HOME", str(src / "hf"))
    os.environ.setdefault("HF_HUB_OFFLINE", "1")
    import open_clip
    hub = "hf-hub:laion/clap2-large-audioxl-s1B"
    model, pre = open_clip.create_model_from_pretrained(hub, device="cpu")
    model = model.float().eval()
    pre = pre()  # the NaFlex patchify transform, uncapped, as the companion's indexer used it
    tok = open_clip.get_tokenizer(hub)
    d = out / "clap2"
    d.mkdir(parents=True, exist_ok=True)

    # The tokenizer's file (r50k_base, GPT-2's byte pairs) and how sentences come out of it.
    snap = next((src / "hf/hub/models--laion--clap2-large-audioxl-s1B/snapshots").iterdir())
    shutil.copy(snap / "open_clip_tiktoken/r50k_base.tiktoken", d / "r50k_base.tiktoken")
    sentences = ["Music that is calm and relaxed.", "A heavy metal song with fast, loud distorted guitars.",
                 "Music for studying.", "A hip hop song with rap vocals over beats.", "Don't stop: it's 1999!"]
    tokens = tok(sentences)
    text = model.encode_text(tokens, normalize=True)

    class Text(torch.nn.Module):
        def __init__(self, m):
            super().__init__()
            self.m = m

        def forward(self, tokens):
            return self.m.encode_text(tokens, normalize=True)

    if not (d / "text.onnx").exists():
      torch.onnx.export(Text(model), (tokens,), str(d / "text.onnx"), input_names=["tokens"], output_names=["embedding"],
                        dynamic_axes={"tokens": {0: "n"}, "embedding": {0: "n"}}, opset_version=18, dynamo=False)

    # Audio: 20 s of a test tone sweep (what the indexer cuts from each song), patchified as the companion did.
    sr = 32000
    t = np.arange(sr * 20) / sr
    wave = (0.3 * np.sin(2 * np.pi * (220 + 40 * t) * t) + 0.05 * np.random.default_rng(1).standard_normal(t.size)).astype(np.float32)
    p = pre((torch.from_numpy(wave)[None, :], sr))
    batch = {k: v[None] for k, v in p.items()}
    # The rotary position tables depend only on the patch grid, which is always 8 x 126 here; the exporter
    # mistranslates the code that builds them, so they go in as fixed numbers, made by the model itself once.
    vit = next(m for m in model.audio.modules() if hasattr(m, "_generate_rope_naflex"))
    made_rope = vit._generate_rope_naflex
    rope_cache = {}

    def fixed_rope(x, patch_coord):
        key = (tuple(x.shape), str(x.dtype))
        if key not in rope_cache:
            rope_cache[key] = made_rope(x, patch_coord).detach().clone()
        return rope_cache[key]

    vit._generate_rope_naflex = fixed_rope
    audio = model.encode_audio(batch, normalize=True)

    class Audio(torch.nn.Module):
        def __init__(self, m):
            super().__init__()
            self.m = m

        def forward(self, patches, patch_coord, patch_valid):
            return self.m.encode_audio({"patches": patches, "patch_coord": patch_coord, "patch_valid": patch_valid}, normalize=True)

    if what == "audio" or not (d / "audio.onnx").exists():
      torch.onnx.export(Audio(model), (batch["patches"], batch["patch_coord"], batch["patch_valid"]), str(d / "audio.onnx"),
                      input_names=["patches", "patch_coord", "patch_valid"], output_names=["embedding"], opset_version=18,
                      dynamo=False)  # fixed: 20 s clips, 8 x 126 patches (the traced patch grid is fixed anyway)
    np.save(d / "ref_wave.npy", wave)
    np.save(d / "ref_patches.npy", batch["patches"][0].numpy())
    json.dump({
        "sentences": sentences,
        "tokens": [[int(x) for x in row] for row in tokens],
        "text": [[round(float(x), 6) for x in row] for row in text],
        "audio": [round(float(x), 6) for x in audio[0]],
        "patches": list(batch["patches"].shape),
        "coord_first": batch["patch_coord"][0][:3].tolist(),
    }, open(d / "reference.json", "w"))
    print("clap2:", tokens.shape, "patches", tuple(batch["patches"].shape))


def roformer():
    sys.path.insert(0, str(src))
    import yaml
    from roformer import separate
    from einops import rearrange, repeat
    model, cfg = separate.load(device="cpu")
    model = model.float().eval()

    class Core(torch.nn.Module):
        """stft [1, F*2, T, 2] (frequencies with left/right interleaved, real and imaginary) -> the vocals' stft."""

        def __init__(self, m):
            super().__init__()
            self.m = m

        def forward(self, stft):
            m = self.m
            x = stft[:, m.freq_indices]
            x = rearrange(x, 'b f t c -> b t (f c)')
            x = m.band_split(x)
            for time_transformer, freq_transformer in m.layers:
                x = rearrange(x, 'b t f d -> b f t d')
                b, f, t, d = x.shape
                # The time attention a few bands at a time: all 60 at once is a 60 x 8 x 801 x 801 matrix (1.2 GB).
                flat = x.reshape(b * f, t, d)
                x = torch.cat([time_transformer(flat[i:i + 4]) for i in range(0, b * f, 4)], dim=0).reshape(b, f, t, d)
                x = rearrange(x, 'b f t d -> b t f d')
                # The frequency attention a slice of time at a time, for the same reason.
                flat = x.reshape(b * t, f, d)
                x = torch.cat([freq_transformer(flat[i:i + 160]) for i in range(0, b * t, 160)], dim=0).reshape(b, t, f, d)
            mask = m.mask_estimators[0](x)
            mask = rearrange(mask, 'b t (f c) -> b f t c', c=2)
            idx = repeat(m.freq_indices, 'f -> b f t c', b=stft.shape[0], t=stft.shape[2], c=2)
            summed = torch.zeros_like(stft).scatter_add(1, idx, mask)
            denom = repeat(m.num_bands_per_freq, 'f -> (f r) 1 1', r=2)
            mask = summed / denom.clamp(min=1e-8)
            re = stft[..., 0] * mask[..., 0] - stft[..., 1] * mask[..., 1]
            im = stft[..., 0] * mask[..., 1] + stft[..., 1] * mask[..., 0]
            return torch.stack([re, im], dim=-1)

    chunk = cfg["audio"]["chunk_size"]
    n_fft, hop = cfg["audio"]["n_fft"], cfg["audio"]["hop_length"]
    rng = np.random.default_rng(2)
    audio = torch.from_numpy((0.1 * rng.standard_normal((1, 2, chunk))).astype(np.float32))
    window = torch.hann_window(n_fft)
    s = torch.stft(audio.reshape(2, chunk), n_fft=n_fft, hop_length=hop, win_length=n_fft, window=window, return_complex=True)
    s = torch.view_as_real(s)                        # [2, F, T, 2]
    s = rearrange(s, 's f t c -> 1 (f s) t c')
    core = Core(model)
    y = core(s)
    # The same as the whole model (through its own STFT) on this chunk?
    full = model(audio)
    yy = rearrange(y, '1 (f s) t c -> s f t c', s=2).clone()
    yy[:, 0] = 0
    rec = torch.istft(torch.view_as_complex(yy.contiguous()), n_fft=n_fft, hop_length=hop, win_length=n_fft, window=window)
    print("roformer core vs whole model, max difference:", float((rec - full[0, :, :rec.shape[-1]]).abs().max()))
    d = out / "roformer"
    d.mkdir(parents=True, exist_ok=True)
    torch.onnx.export(core, (s,), str(d / "vocals.onnx"), input_names=["stft"], output_names=["vocals"], opset_version=18,
                      dynamo=False)
    json.dump({"sample_rate": 44100, "chunk": chunk, "n_fft": n_fft, "hop": hop, "frames": int(s.shape[2])},
              open(d / "config.json", "w"))
    np.save(d / "ref_in.npy", audio[0].numpy())
    np.save(d / "ref_out.npy", rec.numpy())
    print("roformer:", tuple(s.shape))


if what in ("clap", "audio", "all"):
    clap()
if what in ("roformer", "all"):
    roformer()
