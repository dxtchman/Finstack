#!/usr/bin/env bash
# Checks the Android app's JNI layer (apps/android/native/jni) on this computer's JVM: builds libfirefin for
# the desktop, then drives it from Java stand-ins for the Kotlin classes (same names, methods and fields), under
# -Xcheck:jni. Catches what would otherwise only show up as a crash on the phone.
#
#   apps/android/hosttest/run.sh [build-dir]
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../../.." && pwd)"
build="${1:-$root/build-hosttest}"

cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DFIREFIN_BUILD_JNI_HOSTTEST=ON \
    -DFIREFIN_BUILD_TESTS=OFF -DFIREFIN_BUILD_TOOLS=OFF -DFIREFIN_BUILD_AUDIO_TESTS=OFF > /dev/null
cmake --build "$build" --target firefin

classes="$build/hosttest-classes"
rm -rf "$classes" && mkdir -p "$classes"
javac -encoding UTF-8 -d "$classes" "$here"/java/com/andy/firefin/core/*.java
java -Xcheck:jni -Djava.library.path="$build/apps/android/hosttest" -cp "$classes" \
    com.andy.firefin.core.HostTest "$root/tests/fixtures"
