#include "media.hpp"

#include <algorithm>
#include <cstring>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

namespace sidecar::media {
namespace {

std::string avError(int e) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(e, buf, sizeof buf);
    return buf;
}

struct Input {
    AVFormatContext* fmt = nullptr;
    AVCodecContext* dec = nullptr;
    int stream = -1;
    ~Input() {
        avcodec_free_context(&dec);
        avformat_close_input(&fmt);
    }
    bool open(const std::string& path, std::string* error) {
        int e = avformat_open_input(&fmt, path.c_str(), nullptr, nullptr);
        if (e < 0) {
            if (error) *error = "can't open " + path + ": " + avError(e);
            return false;
        }
        avformat_find_stream_info(fmt, nullptr);
        const AVCodec* codec = nullptr;
        stream = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
        if (stream < 0 || !codec) {
            if (error) *error = "no audio in " + path;
            return false;
        }
        dec = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(dec, fmt->streams[stream]->codecpar);
        dec->thread_count = 1;
        if ((e = avcodec_open2(dec, codec, nullptr)) < 0) {
            if (error) *error = "can't decode " + path + ": " + avError(e);
            return false;
        }
        return true;
    }
};

} // namespace

double duration(const std::string& path) {
    Input in;
    if (!in.open(path, nullptr)) return 0;
    return in.fmt->duration > 0 ? static_cast<double>(in.fmt->duration) / AV_TIME_BASE : 0;
}

std::vector<float> decode(const std::string& path, int rate, int channels, double start, double seconds, std::string* error) {
    Input in;
    if (!in.open(path, error)) return {};
    AVStream* st = in.fmt->streams[in.stream];
    if (start > 0) {
        const int64_t ts = static_cast<int64_t>(start / av_q2d(st->time_base));
        av_seek_frame(in.fmt, in.stream, ts, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers(in.dec);
    }
    SwrContext* swr = nullptr;
    AVChannelLayout outLayout;
    av_channel_layout_default(&outLayout, channels);
    if (swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_FLT, rate, &in.dec->ch_layout, in.dec->sample_fmt,
                            in.dec->sample_rate, 0, nullptr) < 0 || swr_init(swr) < 0) {
        swr_free(&swr);
        if (error) *error = "can't convert the audio";
        return {};
    }
    const size_t want = seconds > 0 ? static_cast<size_t>(seconds * rate) * static_cast<size_t>(channels) : SIZE_MAX;
    std::vector<float> out;
    if (seconds > 0) out.reserve(want);
    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    std::vector<float> buf;
    // Samples before start (the seek lands on an earlier frame) are skipped.
    int64_t skip = -1;
    const auto take = [&](AVFrame* f) {
        if (skip < 0 && start > 0 && f && f->pts != AV_NOPTS_VALUE) {
            const double at = static_cast<double>(f->pts) * av_q2d(st->time_base);
            skip = std::max<int64_t>(0, static_cast<int64_t>((start - at) * rate));
        } else if (skip < 0) skip = 0;
        const int max = swr_get_out_samples(swr, f ? f->nb_samples : 0);
        if (max <= 0) return;
        buf.resize(static_cast<size_t>(max) * static_cast<size_t>(channels));
        uint8_t* outp = reinterpret_cast<uint8_t*>(buf.data());
        const int got = swr_convert(swr, &outp, max, f ? const_cast<const uint8_t**>(f->extended_data) : nullptr, f ? f->nb_samples : 0);
        if (got <= 0) return;
        size_t from = 0;
        if (skip > 0) {
            const int64_t s = std::min<int64_t>(skip, got);
            from = static_cast<size_t>(s) * static_cast<size_t>(channels);
            skip -= s;
        }
        const size_t n = static_cast<size_t>(got) * static_cast<size_t>(channels);
        for (size_t i = from; i < n && out.size() < want; i++) out.push_back(buf[i]);
    };
    while (out.size() < want && av_read_frame(in.fmt, pkt) >= 0) {
        if (pkt->stream_index == in.stream && avcodec_send_packet(in.dec, pkt) >= 0)
            while (avcodec_receive_frame(in.dec, frame) >= 0) take(frame);
        av_packet_unref(pkt);
    }
    if (out.size() < want) {
        avcodec_send_packet(in.dec, nullptr);
        while (avcodec_receive_frame(in.dec, frame) >= 0) take(frame);
        take(nullptr);
    }
    av_frame_free(&frame);
    av_packet_free(&pkt);
    swr_free(&swr);
    av_channel_layout_uninit(&outLayout);
    return out;
}

bool writeStems(const std::string& path, const std::vector<float>& music, const std::vector<float>& vocals, int rate,
                int kbps, std::string* error) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    const AVCodec* codec = avcodec_find_encoder_by_name("libopus");
    if (!codec) return fail("this FFmpeg has no libopus encoder");
    AVFormatContext* fmt = nullptr;
    if (avformat_alloc_output_context2(&fmt, nullptr, "ogg", path.c_str()) < 0 || !fmt) return fail("can't make an Ogg file");
    AVCodecContext* enc = avcodec_alloc_context3(codec);
    AVChannelLayout quad = AV_CHANNEL_LAYOUT_QUAD;
    av_channel_layout_copy(&enc->ch_layout, &quad);
    enc->sample_rate = 48000;
    enc->sample_fmt = AV_SAMPLE_FMT_FLT;
    enc->bit_rate = static_cast<int64_t>(kbps) * 1000;
    enc->compression_level = 5;
    av_opt_set_int(enc->priv_data, "mapping_family", 1, 0);
    if (fmt->oformat->flags & AVFMT_GLOBALHEADER) enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    int e = avcodec_open2(enc, codec, nullptr);
    if (e < 0) {
        avcodec_free_context(&enc);
        avformat_free_context(fmt);
        return fail("can't start the Opus encoder: " + avError(e));
    }
    AVStream* st = avformat_new_stream(fmt, nullptr);
    avcodec_parameters_from_context(st->codecpar, enc);
    st->time_base = AVRational{1, 48000};
    bool ok = avio_open(&fmt->pb, path.c_str(), AVIO_FLAG_WRITE) >= 0 && avformat_write_header(fmt, nullptr) >= 0;
    // 4 channels interleaved at the source rate, resampled to Opus's 48 kHz.
    SwrContext* swr = nullptr;
    swr_alloc_set_opts2(&swr, &quad, AV_SAMPLE_FMT_FLT, 48000, &quad, AV_SAMPLE_FMT_FLT, rate, 0, nullptr);
    swr_init(swr);
    const size_t frames = std::min(music.size(), vocals.size()) / 2;
    std::vector<float> four(frames * 4);
    for (size_t i = 0; i < frames; i++) {
        four[i * 4] = music[i * 2];
        four[i * 4 + 1] = music[i * 2 + 1];
        four[i * 4 + 2] = vocals[i * 2];
        four[i * 4 + 3] = vocals[i * 2 + 1];
    }
    const int outMax = static_cast<int>(av_rescale_rnd(static_cast<int64_t>(frames), 48000, rate, AV_ROUND_UP)) + 4096;
    std::vector<float> res(static_cast<size_t>(outMax) * 4);
    const uint8_t* inp = reinterpret_cast<const uint8_t*>(four.data());
    uint8_t* outp = reinterpret_cast<uint8_t*>(res.data());
    int got = swr_convert(swr, &outp, outMax, &inp, static_cast<int>(frames));
    uint8_t* tail = reinterpret_cast<uint8_t*>(res.data() + static_cast<size_t>(std::max(0, got)) * 4);
    got += std::max(0, swr_convert(swr, &tail, outMax - got, nullptr, 0));
    swr_free(&swr);
    AVFrame* frame = av_frame_alloc();
    AVPacket* pkt = av_packet_alloc();
    const int fs = enc->frame_size > 0 ? enc->frame_size : 960;
    int64_t pts = 0;
    const auto drain = [&]() {
        while (avcodec_receive_packet(enc, pkt) >= 0) {
            av_packet_rescale_ts(pkt, enc->time_base, st->time_base);
            pkt->stream_index = st->index;
            if (av_interleaved_write_frame(fmt, pkt) < 0) ok = false;
        }
    };
    for (int at = 0; ok && at < got; at += fs) {
        const int n = std::min(fs, got - at);
        frame->nb_samples = fs;
        frame->format = AV_SAMPLE_FMT_FLT;
        av_channel_layout_copy(&frame->ch_layout, &quad);
        frame->sample_rate = 48000;
        if (av_frame_get_buffer(frame, 0) < 0) {
            ok = false;
            break;
        }
        float* dst = reinterpret_cast<float*>(frame->data[0]);
        std::memset(dst, 0, static_cast<size_t>(fs) * 4 * sizeof(float));
        std::memcpy(dst, res.data() + static_cast<size_t>(at) * 4, static_cast<size_t>(n) * 4 * sizeof(float));
        frame->pts = pts;
        pts += fs;
        if (avcodec_send_frame(enc, frame) < 0) ok = false;
        av_frame_unref(frame);
        drain();
    }
    avcodec_send_frame(enc, nullptr);
    drain();
    if (fmt->pb) {
        if (av_write_trailer(fmt) < 0) ok = false;
        avio_closep(&fmt->pb);
    }
    av_packet_free(&pkt);
    av_frame_free(&frame);
    avcodec_free_context(&enc);
    avformat_free_context(fmt);
    av_channel_layout_uninit(&quad);
    return ok || fail("couldn't write " + path);
}

} // namespace sidecar::media
