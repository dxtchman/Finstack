#!/usr/bin/env bash
# Builds Sonica's own small FFmpeg: audio only, the decoders and file formats a music library has, no network
# code (the engine downloads songs itself), no external libraries, LGPL. A few MB instead of the usual 60+, and
# the same FFmpeg version on every platform: lossless formats decode identically everywhere; lossy ones (MP3, AAC,
# Opus, Vorbis) to within float rounding, since FFmpeg uses each CPU's own SIMD code for them.
# On x86-64 Linux/Intel Macs it needs nasm (FFmpeg's assembly).
#
#   cmake/ffmpeg/build-ffmpeg.sh <platform> <install dir>
#
# platforms: linux | macos | ios | ios-simulator | android-arm64 | android-armv7 | android-x86_64 | wasm
#   android-*: needs ANDROID_NDK_HOME (or ANDROID_NDK_ROOT)
#   ios*, macos: run on a Mac with Xcode
#   wasm: needs Emscripten (emcc) on the PATH
#
# FFMPEG_VARIANT picks what goes in:
#   audio (default)  the above: static libraries, Sonica only
#   media            the one FFmpeg the Android app ships, shared by Sonica and the video player (libmpv,
#                    core/video/cmake/build-libmpv.sh): every audio decoder and format above plus video and
#                    subtitles, libavfilter and libswscale (mpv needs both), shared libraries. On Android also
#                    MediaCodec (--enable-jni --enable-mediacodec) and API level 26. Still LGPL, still no network
#                    code (the app hands mpv its own streams). Only linux and android-*.
# Each variant has its own work folder (FFMPEG_WORK, with "-media" added for the media variant).
#
# The source comes from ffmpeg.org, or from the GitHub mirror (tag n$FFMPEG_VERSION) when that download fails.
#
# Then configure Sonica with -DFFMPEG_ROOT=<install dir>.
set -euo pipefail

FFMPEG_VERSION="${FFMPEG_VERSION:-8.1.3}"
variant="${FFMPEG_VARIANT:-audio}"
platform="${1:?platform}"
prefix="$(mkdir -p "${2:?install dir}" && cd "$2" && pwd)"
jobs="${JOBS:-2}"
work="${FFMPEG_WORK:-${TMPDIR:-/tmp}/sonica-ffmpeg-$platform}"

case "$variant" in
    audio) ;;
    media)
        case "$platform" in
            linux | android-*) ;;
            *) echo "FFMPEG_VARIANT=media is only for linux and android-*" >&2; exit 2 ;;
        esac
        work="$work-media"
        ;;
    *)
        echo "unknown FFMPEG_VARIANT $variant (audio or media)" >&2
        exit 2
        ;;
esac

mkdir -p "$work"
cd "$work"
if [ ! -d "ffmpeg-$FFMPEG_VERSION" ]; then
    if ! { curl -sSfL -o ffmpeg.tar.xz "https://ffmpeg.org/releases/ffmpeg-$FFMPEG_VERSION.tar.xz" && tar xf ffmpeg.tar.xz; }; then
        echo "Could not download FFmpeg from ffmpeg.org; cloning tag n$FFMPEG_VERSION from GitHub instead" >&2
        rm -rf ffmpeg.tar.xz "ffmpeg-$FFMPEG_VERSION"
        git clone -q --depth 1 --branch "n$FFMPEG_VERSION" https://github.com/FFmpeg/FFmpeg "ffmpeg-$FFMPEG_VERSION"
    fi
fi
cd "ffmpeg-$FFMPEG_VERSION"
make distclean >/dev/null 2>&1 || true

# What a music library holds. Float decoders only where FFmpeg has both (mp3float, aac), as the desktop app uses.
decoders="flac,alac,mp3float,mp2float,aac,aac_latm,opus,vorbis,ape,wavpack,tta,wmav1,wmav2,wmapro,wmalossless,\
ac3,eac3,dca,truehd,mlp,mpc7,mpc8,tak,dsd_lsbf,dsd_msbf,dsd_lsbf_planar,dsd_msbf_planar,\
pcm_s16le,pcm_s16be,pcm_s24le,pcm_s24be,pcm_s32le,pcm_s32be,pcm_f32le,pcm_f32be,pcm_f64le,pcm_f64be,\
pcm_u8,pcm_s8,pcm_alaw,pcm_mulaw,pcm_s16le_planar,pcm_s24le_planar,pcm_s32le_planar,pcm_bluray,pcm_dvd"
demuxers="flac,mp3,aac,mov,ogg,matroska,wav,w64,aiff,ape,wv,tta,asf,dsf,iff,caf,ac3,eac3,dts,truehd,mlp,mpc,mpc8,tak,loas,\
pcm_s16le,pcm_s16be,pcm_s24le,pcm_f32le"
parsers="flac,mpegaudio,aac,aac_latm,opus,vorbis,ac3,dca,mlp,mpc,tak"

if [ "$variant" = audio ]; then
common=(
    --prefix="$prefix"
    --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-debug
    --disable-network --disable-avdevice --disable-avfilter --disable-swscale
    --enable-avcodec --enable-avformat --enable-swresample
    --enable-protocol=file,pipe
    --enable-demuxer="$demuxers" --enable-decoder="$decoders" --enable-parser="$parsers"
    --enable-static --disable-shared --enable-pic
)
else
    # The media variant: what a film or TV library holds, for mpv. Video decoders are FFmpeg's own; on Android
    # the *_mediacodec ones (added below) are the phone's hardware decoders, which mpv prefers. AV1 has no
    # software decoder here (FFmpeg's own "av1" only drives hardware): it plays through MediaCodec.
    video_decoders="h264,hevc,vp8,vp9,av1,mpeg1video,mpeg2video,mpeg4,msmpeg4v1,msmpeg4v2,msmpeg4v3,h263,h263p,flv,\
vc1,wmv1,wmv2,wmv3,theora,mjpeg,png"
    # Audio that turns up in videos beyond the music formats: phone recordings (AMR), camcorders (ADPCM), MPEG-1.
    more_audio_decoders="amrnb,amrwb,adpcm_ima_wav,adpcm_ms,mp1float"
    # Text subtitles become ASS for libass; picture subtitles (Blu-ray PGS, DVD, DVB, DivX) are bitmaps.
    subtitle_decoders="ass,ssa,srt,subrip,text,webvtt,movtext,microdvd,mpl2,pjs,realtext,sami,stl,subviewer,subviewer1,\
vplayer,jacosub,ccaption,pgssub,dvdsub,dvbsub,xsub"
    # Containers (mov and matroska above already cover MP4/M4V/3GP and MKV/WebM) and external subtitle files.
    media_demuxers="avi,mpegts,mpegps,mpegvideo,flv,h264,hevc,m4v,ivf,obu,vc1,vc1t,amr,\
ass,srt,webvtt,microdvd,mpl2,mpsub,pjs,realtext,sami,stl,subviewer,subviewer1,vplayer,jacosub,lrc,sup,vobsub,scc"
    media_parsers="h264,hevc,vp8,vp9,av1,mpeg4video,mpegvideo,vc1,h263,mjpeg,png,amr,dvbsub,dvdsub,dvd_nav"
    # MP4/MKV H.264 and HEVC to Annex B (MediaCodec), VP9 superframes, AV1 temporal units, extradata for parsers.
    bsfs="null,h264_mp4toannexb,hevc_mp4toannexb,vp9_superframe_split,av1_frame_split,extract_extradata,aac_adtstoasc"
    # libavfilter: scale/aresample are what filter graphs insert to convert formats; bwdif is mpv's deinterlacer,
    # rotate/transpose/flips its picture turning; the rest are the common --vf/--af filters.
    filters="scale,format,null,bwdif,yadif,rotate,transpose,hflip,vflip,crop,pad,setsar,setdar,fps,setpts,trim,\
aresample,aformat,anull,atempo,volume,pan,loudnorm,dynaudnorm,acompressor,alimiter,equalizer,bass,treble,highpass,\
lowpass,channelmap,amix,atrim,asetpts,asetrate,speechnorm"
    common=(
        --prefix="$prefix"
        --disable-everything --disable-autodetect --disable-programs --disable-doc --disable-debug
        --disable-network --disable-avdevice
        --enable-avcodec --enable-avformat --enable-swresample --enable-avfilter --enable-swscale
        # Threads for software video decoding; zlib for compressed MKV tracks, MP4 headers and PNG.
        --enable-pthreads --enable-zlib
        --enable-protocol=file,pipe
        --enable-demuxer="$demuxers,$media_demuxers"
        --enable-decoder="$decoders,$more_audio_decoders,$video_decoders,$subtitle_decoders"
        --enable-parser="$parsers,$media_parsers"
        --enable-bsf="$bsfs" --enable-filter="$filters"
        --enable-shared --disable-static --enable-pic
    )
fi

case "$platform" in
    linux)
        ./configure "${common[@]}"
        ;;
    macos)
        ./configure "${common[@]}" --extra-cflags="-mmacosx-version-min=11.0" --extra-ldflags="-mmacosx-version-min=11.0"
        ;;
    ios | ios-simulator)
        sdk=iphoneos; target=arm64-apple-ios15.0
        [ "$platform" = ios-simulator ] && sdk=iphonesimulator && target=arm64-apple-ios15.0-simulator
        sysroot="$(xcrun -sdk $sdk --show-sdk-path)"
        ./configure "${common[@]}" --enable-cross-compile --target-os=darwin --arch=arm64 \
            --cc="$(xcrun -sdk $sdk -f clang)" --sysroot="$sysroot" \
            --extra-cflags="-target $target" --extra-ldflags="-target $target"
        ;;
    android-arm64 | android-armv7 | android-x86_64)
        ndk="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:?set ANDROID_NDK_HOME}}"
        host="$(uname -s | tr '[:upper:]' '[:lower:]')-x86_64"
        bin="$ndk/toolchains/llvm/prebuilt/$host/bin"
        api=24
        [ "$variant" = media ] && api=26
        case "$platform" in
            android-arm64) arch=aarch64; cc="$bin/aarch64-linux-android$api-clang"; extra=() ;;
            android-armv7) arch=arm; cc="$bin/armv7a-linux-androideabi$api-clang"; extra=(--cpu=armv7-a --enable-neon) ;;
            android-x86_64) arch=x86_64; cc="$bin/x86_64-linux-android$api-clang"; extra=(--disable-asm) ;;
        esac
        if [ "$variant" = media ]; then
            # The phone's hardware decoders. Shared libraries named plainly (libavcodec.so, as FFmpeg does on
            # Android) and aligned for 16 KB pages (Android 15+).
            extra+=(--enable-jni --enable-mediacodec
                --enable-decoder=h264_mediacodec,hevc_mediacodec,vp8_mediacodec,vp9_mediacodec,av1_mediacodec,mpeg2_mediacodec,mpeg4_mediacodec
                --extra-ldflags="-Wl,-z,max-page-size=16384")
        fi
        ./configure "${common[@]}" "${extra[@]}" --enable-cross-compile --target-os=android --arch=$arch \
            --cc="$cc" --cxx="$cc++" --nm="$bin/llvm-nm" --ar="$bin/llvm-ar" --ranlib="$bin/llvm-ranlib" \
            --strip="$bin/llvm-strip" --extra-cflags="-O2"
        ;;
    wasm)
        # No threads (the Jellyfin page isn't cross-origin isolated) and no assembly.
        emconfigure ./configure "${common[@]}" --enable-cross-compile --target-os=none --arch=x86_32 \
            --disable-asm --disable-pthreads --disable-w32threads --disable-os2threads --disable-runtime-cpudetect \
            --cc=emcc --cxx=em++ --ar=emar --ranlib=emranlib --nm=emnm --dep-cc=emcc --extra-cflags="-O3"
        ;;
    *)
        echo "unknown platform $platform" >&2
        exit 2
        ;;
esac

make -j"$jobs" >/dev/null
make install >/dev/null
echo "FFmpeg $FFMPEG_VERSION ($variant) for $platform is in $prefix"
