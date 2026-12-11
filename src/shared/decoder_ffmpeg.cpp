#include "decoder_ffmpeg.hpp"
#include "disc_audio.hpp"
#include <array>
#include <cstring>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <string>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/avutil.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

namespace sr::media {
void write_ffmpeg_notice(std::ostream& output) {
    output << "\nThis emulator uses shared libraries from the FFmpeg project (https://ffmpeg.org/).\n"
           << "  libavcodec: " << avcodec_license() << '\n'
           << "  libavformat: " << avformat_license() << '\n'
           << "  libavutil: " << avutil_license() << '\n'
           << "  libswresample: " << swresample_license() << '\n'
           << "  libswscale: " << swscale_license() << '\n'
           << "See THIRD-PARTY-NOTICES.md and the release notes for license texts and source.\n";
}

namespace {
void check(int result, const char* operation) {
    if (result >= 0) return;
    std::array<char, AV_ERROR_MAX_STRING_SIZE> message{};
    av_strerror(result, message.data(), message.size());
    throw std::runtime_error(std::string(operation)+": "+message.data());
}
struct Stream {
    AVFormatContext* format = nullptr;
    AVCodecContext* codec = nullptr;
    AVPacket* packet = nullptr;
    AVFrame* frame = nullptr;
    int index = -1;
    bool draining = false;
    Stream() = default;
    Stream(const Stream&) = delete;
    ~Stream() {
        av_frame_free(&frame); av_packet_free(&packet);
        avcodec_free_context(&codec); avformat_close_input(&format);
    }
    void open(const std::filesystem::path& file, AVMediaType type) {
        const auto utf8 = file.u8string();
        check(avformat_open_input(&format, reinterpret_cast<const char*>(utf8.c_str()), nullptr, nullptr), "Open disc media");
        check(avformat_find_stream_info(format, nullptr), "Read disc streams");
        const AVCodec* decoder = nullptr;
        index = av_find_best_stream(format, type, -1, -1, &decoder, 0);
        check(index, "Find disc stream");
        codec = avcodec_alloc_context3(decoder);
        if (!codec) throw std::bad_alloc();
        check(avcodec_parameters_to_context(codec, format->streams[index]->codecpar), "Configure disc decoder");
        // Disc video is independent of the board timeline. Two codec workers
        // can decode the fast-transport stream across spare cabinet cores;
        // libavcodec still returns pictures in timestamp order. Keep audio's
        // independent stream single-threaded and retain exact seek/PTS checks.
        codec->thread_count = type==AVMEDIA_TYPE_VIDEO ? 2 : 1;
        check(avcodec_open2(codec, decoder, nullptr), "Open disc decoder");
        packet = av_packet_alloc(); frame = av_frame_alloc();
        if (!packet || !frame) throw std::bad_alloc();
    }
    AVRational time_base() const { return format->streams[index]->time_base; }
    void seek(std::int64_t value, AVRational units) {
        const auto target = av_rescale_q(value, units, time_base());
        check(av_seek_frame(format, index, target, AVSEEK_FLAG_BACKWARD), "Seek disc");
        avcodec_flush_buffers(codec);
        av_packet_unref(packet); av_frame_unref(frame); draining = false;
    }
    bool next() {
        av_frame_unref(frame);
        for (;;) {
            const int received = avcodec_receive_frame(codec, frame);
            if (received == 0) return true;
            if (received == AVERROR_EOF) return false;
            if (received != AVERROR(EAGAIN)) check(received, "Decode disc frame");
            if (draining) throw std::runtime_error("Disc decoder requested input after drain");
            int read;
            do {
                av_packet_unref(packet);
                read = av_read_frame(format, packet);
            } while (read >= 0 && packet->stream_index != index);
            if (read == AVERROR_EOF) {
                check(avcodec_send_packet(codec, nullptr), "Drain disc decoder"); draining = true;
            } else {
                check(read, "Read disc packet");
                // receive_frame returned EAGAIN, so the API guarantees acceptance.
                check(avcodec_send_packet(codec, packet), "Submit disc packet");
            }
        }
    }
};
}
struct VideoDecoder::Impl {
    Stream stream;
    SwsContext* scale = nullptr;
    std::vector<std::uint8_t> conversion;
    int width=0, height=0;
    struct Cached {
        std::int64_t pts=std::numeric_limits<std::int64_t>::min();
        AVFrame* source=av_frame_alloc();
        std::vector<std::uint32_t> pixels;
        bool converted=false;
        Cached(){if(!source)throw std::bad_alloc();}
        ~Cached(){av_frame_free(&source);}
        Cached(const Cached&)=delete;
        Cached& operator=(const Cached&)=delete;
    };
    std::array<Cached,3> recent;
    unsigned slot=0;
    std::int64_t pts = std::numeric_limits<std::int64_t>::min();
    const std::vector<std::uint32_t>& image(Cached& cached) {
        if(cached.converted)return cached.pixels;
        const auto* f=cached.source;
        // RF bundles store a weave of two chroma grids, not one progressive
        // chroma grid shared by adjacent raster lines. Process each field
        // separately and weave the converted lines into the original raster.
        const bool rf_fields=width==720 && height==524;
        if(rf_fields && f->format!=AV_PIX_FMT_YUV420P && f->format!=AV_PIX_FMT_YUV422P)
            throw std::runtime_error("RF profile requires woven planar 4:2:0 or 4:2:2");
        const int rows=rf_fields ? f->height/2 : f->height;
        scale=sws_getCachedContext(scale,f->width,rows,AVPixelFormat(f->format),f->width,rows,
                                  AV_PIX_FMT_BGRA,SWS_BILINEAR,nullptr,nullptr,nullptr);
        if(!scale)throw std::runtime_error("Cannot create disc color converter");
        const int colorspace=f->colorspace==AVCOL_SPC_BT709?SWS_CS_ITU709:SWS_CS_ITU601;
        const auto* coefficients=sws_getCoefficients(colorspace);
        check(sws_setColorspaceDetails(scale,coefficients,f->color_range==AVCOL_RANGE_JPEG,
                                      coefficients,1,0,1<<16,1<<16),"Configure disc colors");
        std::uint8_t* output[]{conversion.data(),nullptr,nullptr,nullptr};
        int stride[]{f->width*4,0,0,0};
        if(rf_fields) {
            stride[0]*=2;
            for(int parity=0;parity<2;++parity) {
                const std::uint8_t* input[4]{};
                int input_stride[4]{};
                for(int plane=0;plane<3;++plane) {
                    input[plane]=f->data[plane]+parity*f->linesize[plane];
                    input_stride[plane]=2*f->linesize[plane];
                }
                output[0]=conversion.data()+parity*f->width*4;
                if(sws_scale(scale,input,input_stride,0,rows,output,stride)!=rows)
                    throw std::runtime_error("Incomplete RF field color conversion");
            }
        } else if(sws_scale(scale,f->data,f->linesize,0,f->height,output,stride)!=f->height) {
            throw std::runtime_error("Incomplete disc color conversion");
        }
        cached.pixels.resize(std::size_t(f->width)*f->height);
        std::memcpy(cached.pixels.data(),conversion.data(),cached.pixels.size()*4);
        cached.converted=true;return cached.pixels;
    }
    ~Impl() { sws_freeContext(scale); }
};
VideoDecoder::VideoDecoder(const std::filesystem::path& file, int width, int height) : p(std::make_unique<Impl>()) {
    p->stream.open(file, AVMEDIA_TYPE_VIDEO);
    if (!((width==760 && height==488) || (width==720 && height==524)) ||
        p->stream.codec->width != width || p->stream.codec->height != height)
        throw std::runtime_error("Video geometry does not match the selected media profile");
    p->width=width; p->height=height;
    // Keep SIMD conversion padding outside the image exposed to callers.
    p->conversion.resize(std::size_t(width)*height*4+AV_INPUT_BUFFER_PADDING_SIZE);
}
VideoDecoder::~VideoDecoder() = default;
// Seek to a decoder entry point, then let the ordinal reader decode through
// to the exact requested picture. Container timestamps are not guest fields.
void VideoDecoder::seek(std::int64_t target) {
    p->stream.seek(target, {1, media_timestamp_ticks_per_second});
    p->pts = std::numeric_limits<std::int64_t>::min();
}
std::int64_t VideoDecoder::timestamp() const { return p->pts; }
const std::vector<std::uint32_t>& VideoDecoder::decode(std::int64_t target) {
    if(target<0) throw std::out_of_range("Negative disc video timestamp");
    // A prediction can run one or two frames beyond the next real request.
    // Retain referenced decoder frames for exact backward corrections. Convert
    // only the requested image; skipped predecessors need no BGRA copy/scale.
    // Each AVFrame owns buffer references through stream advance and seek.
    for(auto& cached:p->recent)
        if(cached.pts>=target-2 && cached.pts<=target+2) return p->image(cached);
    if(p->pts>target+2) seek(target);
    while (p->pts < target-2) {
        if (!p->stream.next()) throw std::runtime_error("End of disc before requested frame");
        const auto* f = p->stream.frame;
        if (f->best_effort_timestamp == AV_NOPTS_VALUE) throw std::runtime_error("Disc video has no timestamp");
        p->pts=av_rescale_q(f->best_effort_timestamp,p->stream.time_base(),{1,media_timestamp_ticks_per_second});
        // Skip leading decode frames well before the target. Allow only
        // two 100 ns ticks of positive timestamp rounding at the match.
        constexpr int lead_frame_tolerance_ticks = 667334;
        constexpr int match_rounding_ticks = 2;
        if (p->pts < target-lead_frame_tolerance_ticks) continue;
        if (p->pts > target+match_rounding_ticks) throw std::runtime_error("Decoder frame timestamp differs from index");
        if (f->width != p->width || f->height != p->height) throw std::runtime_error("Disc video geometry changed");
        auto& cached=p->recent[p->slot%p->recent.size()];
        av_frame_unref(cached.source);
        cached.pts=std::numeric_limits<std::int64_t>::min();cached.converted=false;
        const int retained=av_frame_ref(cached.source,f);
        if(retained<0) {
            // Force an exact seek on retry after a failed reference allocation.
            p->pts=std::numeric_limits<std::int64_t>::max();
            check(retained,"Retain decoded predecessor");
        }
        cached.pts=p->pts;
        ++p->slot;
    }
    return p->image(p->recent[(p->slot-1)%p->recent.size()]);
}
struct AudioDecoder::Impl {
    Stream stream;
    SwrContext* resample = nullptr;
    std::int64_t next_sample = 0;
    ~Impl() { swr_free(&resample); }
};
AudioDecoder::AudioDecoder(const std::filesystem::path& file) : p(std::make_unique<Impl>()) {
    p->stream.open(file,AVMEDIA_TYPE_AUDIO);
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    check(swr_alloc_set_opts2(&p->resample,&stereo,AV_SAMPLE_FMT_S16,disc_audio_sample_rate_hz,
        &p->stream.codec->ch_layout,p->stream.codec->sample_fmt,p->stream.codec->sample_rate,0,nullptr), "Configure disc resampler");
    check(swr_init(p->resample), "Open disc resampler");
}
AudioDecoder::~AudioDecoder() = default;
void AudioDecoder::seek(std::int64_t sample) {
    // AAC needs an earlier packet to rebuild overlap history. At the beginning
    // of an MP4, that packet can have a negative PTS and carry skip-sample data;
    // seeking to zero would omit it and incorrectly fade in the first block.
    constexpr int decoder_preroll_samples = 4096;
    p->stream.seek(sample-decoder_preroll_samples,{1,disc_audio_sample_rate_hz});
    swr_close(p->resample); check(swr_init(p->resample), "Reset disc resampler");
    p->next_sample=sample;
}
bool AudioDecoder::next(std::vector<short>& stereo,std::int64_t& first_sample) {
    for (;;) {
        const bool decoded = p->stream.next();
        const AVFrame* frame = decoded ? p->stream.frame : nullptr;
        const auto delay = swr_get_delay(p->resample,disc_audio_sample_rate_hz);
        if (!decoded && delay == 0) return false;
        const int capacity = swr_get_out_samples(p->resample, decoded ? frame->nb_samples : 0);
        check(capacity,"Size disc resample buffer");
        // Packed conversion storage includes SIMD tail space; resize to the
        // actual logical sample count only after libswresample has finished.
        stereo.resize(std::size_t(capacity)*2+AV_INPUT_BUFFER_PADDING_SIZE/sizeof(short));
        std::uint8_t* output[]{reinterpret_cast<std::uint8_t*>(stereo.data())};
        if (decoded && frame->best_effort_timestamp != AV_NOPTS_VALUE)
            p->next_sample = av_rescale_q(frame->best_effort_timestamp, p->stream.time_base(),
                                          {1, disc_audio_sample_rate_hz}) - delay;
        first_sample=p->next_sample;
        const int count=swr_convert(p->resample,output,capacity,
            decoded ? const_cast<const std::uint8_t**>(frame->extended_data) : nullptr,
            decoded ? frame->nb_samples : 0);
        check(count,"Resample disc audio"); stereo.resize(std::size_t(count)*2);
        p->next_sample+=count;
        if (count) return true;
        if (!decoded) return false;
    }
}
} // namespace sr::media
