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
    mv "$tmp"/kokoro-int8-multi-lang-v1_0 "$data/models/kokoro"
    rm -rf "$tmp"
fi
systemctl --user daemon-reload
echo "Installed. Start it with: systemctl --user enable --now finstack-sidecar"
