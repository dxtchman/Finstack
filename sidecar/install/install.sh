#!/usr/bin/env bash
# Installs Finstack Sidecar for this user: the program, its service, and (with --models) the voice model.
#   sidecar/install/install.sh [--models]
# Build first: cmake -S . -B build-sidecar -DFINSTACK_BUILD_SIDECAR=ON -DFINSTACK_ONNXRUNTIME_ROOT=<onnxruntime dir>
#              cmake --build build-sidecar --target finstack-sidecar
set -euo pipefail
here="$(cd "$(dirname "$0")/../.." && pwd)"
data="${XDG_DATA_HOME:-$HOME/.local/share}/finstack-sidecar"
install -Dm755 "$here/build-sidecar/sidecar/finstack-sidecar" "$HOME/.local/bin/finstack-sidecar"
install -Dm644 "$here/sidecar/install/finstack-sidecar.service" "$HOME/.config/systemd/user/finstack-sidecar.service"
mkdir -p "$data/models" "$data/cache" "$data/sound"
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
    echo "Now build with -DFINSTACK_ONNXRUNTIME_ROOT=$data/onnxruntime and run this again without --models."
fi
systemctl --user daemon-reload
echo "Installed. Start it with: systemctl --user enable --now finstack-sidecar"
