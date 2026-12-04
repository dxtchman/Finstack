#!/usr/bin/env bash
# Builds libmpv, the video player of Finstack's Android app, with everything it needs, as shared libraries the
# app's libfinstack.so links against. All of it LGPL: FFmpeg without --enable-gpl/--enable-nonfree, mpv with
# -Dgpl=false. Every source is a release tag cloned from GitHub. Runs on Linux; needs git, meson, ninja,
# pkg-config and python3 (and nasm on x86-64).
#
#   core/video/cmake/build-libmpv.sh <platform> <install dir>
#
# platforms:
#   android-arm64   the real target: arm64-v8a, API level 26, the NDK from ANDROID_NDK_HOME (or ANDROID_NDK_ROOT)
#   linux           this computer, to check the script itself
#
# In order: FFmpeg (the media variant of core/audio/cmake/ffmpeg/build-ffmpeg.sh, the one FFmpeg the app ships,
# shared by Sonica and mpv), FreeType, FriBidi, HarfBuzz, libass, libplacebo (OpenGL/GLES only: no Vulkan,
# glslang or shaderc) and mpv as libmpv (no mpv program, no Lua or JavaScript).
#
# What ends up in <install dir>:
#   include/mpv/          client.h, render.h, render_gl.h, stream_cb.h
#   include/libav*/, include/libsw*/
#                         FFmpeg's headers (libavcodec/jni.h has av_jni_set_java_vm)
#   lib/                  libmpv.so, libavcodec.so, libavformat.so, libavutil.so, libavfilter.so, libswscale.so,
#                         libswresample.so. Android: plain SONAMEs (libmpv.so, not libmpv.so.2), LOAD segments
#                         aligned for 16 KB pages, stripped. Linux: the usual versioned names and links.
#   lib/pkgconfig/        mpv.pc and FFmpeg's .pc files
#   versions.txt          every component and its tag
# FreeType, FriBidi, HarfBuzz, libass and libplacebo are linked into libmpv.so (static, their symbols hidden: it
# exports only mpv_*), and so is the C++ runtime HarfBuzz and libplacebo need: no libc++_shared.so to ship.
#
# JOBS: parallel jobs (default 2). LIBMPV_WORK: the work folder (default $TMPDIR/finstack-libmpv-<platform>);
# sources stay there between runs, everything is rebuilt each time.
set -euo pipefail

FREETYPE_TAG=VER-2-15-0
FRIBIDI_TAG=v1.0.18
HARFBUZZ_TAG=15.2.0
LIBASS_TAG=0.17.5
LIBPLACEBO_TAG=v7.387.0
MPV_TAG=v0.42.0
ANDROID_API=26

platform="${1:?platform (android-arm64 or linux)}"
prefix="$(mkdir -p "${2:?install dir}" && cd "$2" && pwd)"
jobs="${JOBS:-2}"
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_ffmpeg="$here/../../audio/cmake/ffmpeg/build-ffmpeg.sh"
work="${LIBMPV_WORK:-${TMPDIR:-/tmp}/finstack-libmpv-$platform}"
src="$work/src"
builds="$work/build"
# The static libraries go here, not into <install dir>: only what the app needs ends up there.
deps="$work/deps"

mkdir -p "$src" "$builds"
rm -rf "$deps"

case "$platform" in
    android-arm64)
        ndk="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:?set ANDROID_NDK_HOME}}"
        export ANDROID_NDK_HOME="$ndk"
        bin="$ndk/toolchains/llvm/prebuilt/linux-x86_64/bin"
        cc="$bin/aarch64-linux-android$ANDROID_API-clang"
        strip="$bin/llvm-strip"
        # Android 15+ phones with 16 KB pages refuse libraries aligned for 4 KB.
        link_args="-Wl,-z,max-page-size=16384"
        # The NDK's static C++ runtime (libc++ and its ABI library), not libc++_shared.so.
        cxx_runtime="-lc++_static -lc++abi"
        platform_note="android-arm64 (arm64-v8a), API level $ANDROID_API, NDK $(sed -n 's/^Pkg.Revision *= *//p' "$ndk/source.properties")"
        machine_file=--cross-file
        cat > "$work/machine.ini" <<EOF
[binaries]
c = '$cc'
cpp = '$cc++'
ar = '$bin/llvm-ar'
nm = '$bin/llvm-nm'
ranlib = '$bin/llvm-ranlib'
strip = '$strip'
pkg-config = ['pkg-config', '--static']

[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'armv8-a'
endian = 'little'
EOF
        ;;
    linux)
        strip=strip
        link_args=""
        cxx_runtime="-lstdc++"
        platform_note="linux ($(uname -m))"
        machine_file=--native-file
        cat > "$work/machine.ini" <<EOF
[binaries]
pkg-config = ['pkg-config', '--static']
EOF
        ;;
    *)
        echo "unknown platform $platform (android-arm64 or linux)" >&2
        exit 2
        ;;
esac
# pkg-config sees only what this script built (FFmpeg in <install dir>, the rest in deps), never this computer's
# own libraries. --static (above): the static libraries' own dependencies are linked into libmpv.so too.
cat >> "$work/machine.ini" <<EOF

[properties]
pkg_config_libdir = ['$prefix/lib/pkgconfig', '$deps/lib/pkgconfig']
EOF

# fetch <name> <tag> <GitHub repo> [submodule...]
fetch() {
    local name=$1 tag=$2 repo=$3
    shift 3
    if [ "$(cat "$src/$name.tag" 2>/dev/null)" != "$tag" ]; then
        rm -rf "${src:?}/$name" "$src/$name.tag"
        git clone -q -c advice.detachedHead=false --depth 1 --branch "$tag" "https://github.com/$repo" "$src/$name"
        if [ $# -gt 0 ]; then
            git -C "$src/$name" submodule update -q --init --depth 1 "$@"
        fi
        echo "$tag" > "$src/$name.tag"
    fi
}

# build <name> <install prefix> <static|shared> [meson option...]
build() {
    local name=$1 dest=$2 kind=$3
    shift 3
    echo "::group::$name"
    rm -rf "${builds:?}/$name"
    meson setup "$builds/$name" "$src/$name" "$machine_file" "$work/machine.ini" \
        --prefix "$dest" --libdir lib --buildtype release --default-library "$kind" --wrap-mode nodownload \
        -Dc_link_args="$link_args" -Dcpp_link_args="$link_args" "$@"
    ninja -C "$builds/$name" -j "$jobs"
    meson install -C "$builds/$name" --quiet
    echo "::endgroup::"
}

# Meson leaves the C++ runtime out of a static C++ library's .pc file (meson issue 11300). libmpv.so is C and
# linked by the C compiler, so it has to be named.
add_cxx_runtime() {
    local pc="$deps/lib/pkgconfig/$1.pc"
    if grep -q '^Libs.private:' "$pc"; then
        sed -i "s|^Libs.private:.*|& $cxx_runtime|" "$pc"
    else
        echo "Libs.private: $cxx_runtime" >> "$pc"
    fi
}

echo "::group::FFmpeg"
FFMPEG_VARIANT=media FFMPEG_WORK="$work/ffmpeg" JOBS="$jobs" bash "$build_ffmpeg" "$platform" "$prefix"
echo "::endgroup::"

fetch freetype "$FREETYPE_TAG" freetype/freetype
build freetype "$deps" static -Dbrotli=disabled -Dbzip2=disabled -Dharfbuzz=disabled -Dpng=disabled \
    -Dzlib=internal -Dhvf=disabled -Dtests=disabled

fetch fribidi "$FRIBIDI_TAG" fribidi/fribidi
build fribidi "$deps" static -Ddocs=false -Dbin=false -Dtests=false

fetch harfbuzz "$HARFBUZZ_TAG" harfbuzz/harfbuzz
build harfbuzz "$deps" static -Dfreetype=enabled -Dglib=disabled -Dgobject=disabled -Dcairo=disabled \
    -Dchafa=disabled -Dpng=disabled -Dzlib=disabled -Dicu=disabled -Dgraphite=disabled -Dgraphite2=disabled \
    -Dfontations=disabled -Dharfrust=disabled -Dkbts=disabled -Dwasm=disabled -Draster=disabled -Dvector=disabled \
    -Dgpu=disabled -Dgpu_demo=disabled -Dsubset=disabled -Dtests=disabled -Dintrospection=disabled -Ddocs=disabled \
    -Dutilities=disabled -Dbenchmark=disabled
add_cxx_runtime harfbuzz

# No fontconfig: libass gets its fonts from mpv (the files' own attached fonts, and the font files mpv is pointed
# at), not by searching the system.
fetch libass "$LIBASS_TAG" libass/libass
build libass "$deps" static -Dfontconfig=disabled -Ddirectwrite=disabled -Dcoretext=disabled \
    -Dlibunibreak=disabled -Drequire-system-font-provider=false -Dtest=disabled -Dcompare=disabled \
    -Dprofile=disabled -Dfuzz=disabled -Dcheckasm=disabled

# glad (OpenGL loader), Jinja and MarkupSafe (to generate it) and fast_float come as submodules.
fetch libplacebo "$LIBPLACEBO_TAG" haasn/libplacebo 3rdparty/glad 3rdparty/jinja 3rdparty/markupsafe 3rdparty/fast_float
build libplacebo "$deps" static -Dopengl=enabled -Dvulkan=disabled -Dvk-proc-addr=disabled -Dd3d11=disabled \
    -Dglslang=disabled -Dshaderc=disabled -Dlcms=disabled -Ddovi=enabled -Dlibdovi=disabled -Dunwind=disabled \
    -Dxxhash=disabled -Ddemos=false -Dtests=false -Dbench=false -Dfuzz=false
add_cxx_runtime libplacebo

# mpv: only libmpv. The app gives mpv its streams (mpv_stream_cb_add_ro), so no libcurl, Blu-ray, DVD or archives.
# zlib for compressed MKV tracks. iconv is off: Android's C library has it only from API level 28.
mpv_options=(
    -Dlibmpv=true -Dcplayer=false -Dgpl=false -Dbuild-date=false -Dtests=false -Dfuzzers=false
    -Dlua=disabled -Djavascript=disabled -Dcplugins=disabled -Dvapoursynth=disabled -Drubberband=disabled
    -Dlibcurl=disabled -Dlibarchive=disabled -Dlibbluray=disabled -Ddvdnav=disabled -Ddvda=disabled
    -Dcdda=disabled -Ddvbin=disabled -Dlibavdevice=disabled -Diconv=disabled -Duchardet=disabled -Dzimg=disabled
    -Dlcms2=disabled -Djpeg=disabled -Dsubrandr=disabled -Dsdl2-gamepad=disabled -Dzlib=enabled
    -Dmanpage-build=disabled -Dhtml-build=disabled -Dpdf-build=disabled
    -Dalsa=disabled -Djack=disabled -Dopenal=disabled -Doss-audio=disabled -Dpipewire=disabled -Dpulse=disabled
    -Dsdl2-audio=disabled -Dsndio=disabled
    -Dgl=enabled -Dvulkan=disabled -Dshaderc=disabled -Dspirv-cross=disabled -Dx11=disabled -Dwayland=disabled
    -Ddrm=disabled -Dgbm=disabled -Dvaapi=disabled -Dvdpau=disabled -Dcuda-hwaccel=disabled -Dcuda-interop=disabled
    -Dcaca=disabled -Dsixel=disabled -Dsdl2-video=disabled -Dxv=disabled -Ddmabuf-wayland=disabled
    # Fail at link time on anything missing, instead of when the phone loads the library.
    -Db_lundef=true
)
case "$platform" in
    android-*)
        # vo=gpu/gpu-next on a Surface (egl-android), hwdec=mediacodec(-copy) and vo=mediacodec_embed,
        # AImageReader (android-media-ndk), and the AudioTrack, AAudio and OpenSL ES audio outputs.
        mpv_options+=(-Degl-android=enabled -Dandroid-media-ndk=enabled
            -Daudiotrack=enabled -Daaudio=enabled -Dopensles=enabled)
        ;;
    *)
        mpv_options+=(-Degl-android=disabled -Dandroid-media-ndk=disabled
            -Daudiotrack=disabled -Daaudio=disabled -Dopensles=disabled)
        ;;
esac
fetch mpv "$MPV_TAG" mpv-player/mpv
# --exclude-libs: the static libraries' symbols (libass, libplacebo, libc++ ...) stay inside libmpv.so.
link_args="$link_args${link_args:+ }-Wl,--exclude-libs,ALL"
build mpv "$prefix" shared "${mpv_options[@]}"

# FFmpeg installs its examples there; nothing the app needs.
rm -rf "${prefix:?}/share"
for so in "$prefix"/lib/lib*.so*; do
    [ -L "$so" ] || "$strip" --strip-unneeded "$so"
done

ffmpeg_version="$(sed -n 's/^#define FFMPEG_VERSION "n\{0,1\}\(.*\)"/\1/p' "$prefix/include/libavutil/ffversion.h")"
cat > "$prefix/versions.txt" <<EOF
platform    $platform_note
ffmpeg      n$ffmpeg_version (build-ffmpeg.sh FFMPEG_VARIANT=media; LGPL 2.1 or later)
freetype    $FREETYPE_TAG
fribidi     $FRIBIDI_TAG
harfbuzz    $HARFBUZZ_TAG
libass      $LIBASS_TAG
libplacebo  $LIBPLACEBO_TAG
mpv         $MPV_TAG (libmpv, -Dgpl=false; LGPL 2.1 or later)
EOF

cat "$prefix/versions.txt"
ls -l "$prefix/lib"
echo "libmpv for $platform is in $prefix"
