#!/usr/bin/env bash
# Installs Firefin Sidecar for this user: the program, its service, and (with --models) the voice model.
#   sidecar/install/install.sh [--models]
# Build first: cmake -S . -B build-sidecar -DFIREFIN_BUILD_SIDECAR=ON -DFIREFIN_ONNXRUNTIME_ROOT=<onnxruntime dir>
#              cmake --build build-sidecar --target firefin-sidecar
# (ONNX Runtime from where it is at build time: the installed program also finds it in the data folder.)
set -euo pipefail
here="$(cd "$(dirname "$0")/../.." && pwd)"
data="${XDG_DATA_HOME:-$HOME/.local/share}/firefin-sidecar"
config="${XDG_CONFIG_HOME:-$HOME/.config}/firefin-sidecar/config.json"
units="$HOME/.config/systemd/user"
bin="$here/build-sidecar/sidecar/firefin-sidecar"
if [[ ! -x "$bin" ]]; then
    echo "$bin isn't there: build it first (see the top of this file)." >&2
    exit 1
fi

# Before the rename to Firefin the Sidecar was finstack-sidecar. Its service is stopped and switched off, and its
# folders (the models, the voices, the sound map, the settings) move to the new names, once; the new service then
# runs if the old one did.
switch_on=0
if [[ -f "$units/finstack-sidecar.service" ]]; then
    if systemctl --user is-enabled --quiet finstack-sidecar || systemctl --user is-active --quiet finstack-sidecar; then
        switch_on=1
    fi
    systemctl --user disable --now finstack-sidecar 2>/dev/null || true
fi
old_data="${XDG_DATA_HOME:-$HOME/.local/share}/finstack-sidecar"
old_config="${XDG_CONFIG_HOME:-$HOME/.config}/finstack-sidecar"
if [[ -d "$old_data" && ! -e "$data" ]]; then mv "$old_data" "$data"; fi
if [[ -d "$old_config" && ! -e "$(dirname "$config")" ]]; then mv "$old_config" "$(dirname "$config")"; fi
# Settings that named the old folders name the new ones.
if [[ -f "$config" ]]; then sed -i 's#/finstack-sidecar\([/"]\)#/firefin-sidecar\1#g' "$config"; fi

install -Dm755 "$bin" "$HOME/.local/bin/firefin-sidecar"
install -Dm644 "$here/sidecar/install/firefin-sidecar.service" "$units/firefin-sidecar.service"
rm -f "$units/finstack-sidecar.service" "$HOME/.local/bin/finstack-sidecar"
install -Dm644 "$here/sidecar/chatterbox/worker.py" "$data/chatterbox/worker.py"
mkdir -p "$data/models" "$data/cache" "$data/sound" "$data/voices"

# The natural voices (Chatterbox Turbo on the graphics card) use what the old companion left on this PC: its Python
# environment (PyTorch for ROCm, the chatterbox package), its copy of the model and the narrators' clips. Nothing is
# downloaded. Without them the Sidecar speaks with Kokoro.
old="${XDG_DATA_HOME:-$HOME/.local/share}/jellywave-voice"
if [[ -d "$old/voices" ]]; then
    mkdir -p "$data/chatterbox/conds" "$data/chatterbox/miopen"
    # -p keeps the clips' dates: each voice's conditionals are named by them, so the old ones are used as they are.
    cp -pn "$old"/voices/*.wav "$data/voices/" 2>/dev/null || true
    cp -pn "$old"/conds/*.pt "$data/chatterbox/conds/" 2>/dev/null || true
    cp -pn "$old"/miopen/* "$data/chatterbox/miopen/" 2>/dev/null || true
fi
model="$(ls -d "$old"/hf/hub/models--ResembleAI--chatterbox-turbo/snapshots/*/ 2>/dev/null | head -1 || true)"
if [[ -x "$old/venv/bin/python" && -n "$model" ]]; then
    # The card's override, as the old companion's service had it (RDNA2 cards other than the 6800/6900 need one).
    gfx="$(grep -ho 'HSA_OVERRIDE_GFX_VERSION=[0-9.]*' "$HOME/.config/systemd/user/jellywave-voice.service" 2>/dev/null | head -1 | cut -d= -f2 || true)"
    mkdir -p "$(dirname "$config")"
    python3 - "$config" "$old/venv/bin/python" "${model%/}" "$gfx" <<'EOF'
import json, os, sys
path, python, model, gfx = sys.argv[1:5]
cfg = json.load(open(path)) if os.path.exists(path) else {}
cfg.setdefault("chatterbox-python", python)
cfg.setdefault("chatterbox-model", model)
if gfx:
    cfg.setdefault("chatterbox-env", {}).setdefault("HSA_OVERRIDE_GFX_VERSION", gfx)
json.dump(cfg, open(path, "w"), indent=2)
EOF
fi

if [[ "${1:-}" == "--models" ]]; then
    # Kokoro-82M (Apache-2.0) in the sherpa-onnx package layout: about 125 MB.
    url="https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/kokoro-int8-multi-lang-v1_0.tar.bz2"
    tmp="$(mktemp -d)"
    curl -fL --progress-bar "$url" -o "$tmp/kokoro.tar.bz2"
    tar -xjf "$tmp/kokoro.tar.bz2" -C "$tmp"
    rm -rf "$data/models/kokoro"
    mkdir -p "$data/models/kokoro"
    for f in model.int8.onnx voices.bin tokens.txt lexicon-us-en.txt lexicon-gb-en.txt LICENSE; do
        mv "$tmp/kokoro-int8-multi-lang-v1_0/$f" "$data/models/kokoro/"
    done
    rm -rf "$tmp"
    # ONNX Runtime (MIT), built by the sherpa-onnx maintainer (microsoft/onnxruntime's GitHub page is gone): ~8 MB.
    ort="https://github.com/csukuangfj/onnxruntime-libs/releases/download/v1.31.0/onnxruntime-linux-x64-glibc2_17-MinSizeRel-1.31.0.zip"
    tmp="$(mktemp -d)"
    curl -fL --progress-bar "$ort" -o "$tmp/ort.zip"
    (cd "$tmp" && unzip -q ort.zip)
    rm -rf "$data/onnxruntime"
    mv "$tmp"/onnxruntime-linux-x64-glibc2_17-MinSizeRel-1.31.0 "$data/onnxruntime"
    rm -rf "$tmp"
    echo "Now build with -DFIREFIN_ONNXRUNTIME_ROOT=$data/onnxruntime and run this again without --models."
fi
systemctl --user daemon-reload
if [[ "$switch_on" == 1 ]]; then
    systemctl --user enable --now firefin-sidecar
    echo "Installed, and started in place of finstack-sidecar."
else
    echo "Installed. Start it with: systemctl --user enable --now firefin-sidecar"
fi
