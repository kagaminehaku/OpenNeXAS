#include "movie.h"

#include "minimp3/minimp3.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

namespace nexas {

namespace {

std::filesystem::path utf8_path(const std::string& s) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
#else
    return std::filesystem::u8path(s);
#endif
}

void put32(std::vector<uint8_t>& out, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) out[at + i] = static_cast<uint8_t>(v >> (8 * i));
}

// The header of a 16-bit RIFF WAVE in the first 44 bytes of its own data.
void wave_header(std::vector<uint8_t>& wave, int rate, int channels) {
    const uint32_t data = static_cast<uint32_t>(wave.size() - 44);
    std::memcpy(wave.data(), "RIFF", 4);
    put32(wave, 4, 36 + data);
    std::memcpy(wave.data() + 8, "WAVEfmt ", 8);
    put32(wave, 16, 16);
    wave[20] = 1; wave[21] = 0;                          // PCM
    wave[22] = static_cast<uint8_t>(channels); wave[23] = 0;
    put32(wave, 24, static_cast<uint32_t>(rate));
    put32(wave, 28, static_cast<uint32_t>(rate * channels * 2));
    wave[32] = static_cast<uint8_t>(channels * 2); wave[33] = 0;
    wave[34] = 16; wave[35] = 0;
    std::memcpy(wave.data() + 36, "data", 4);
    put32(wave, 40, data);
}

// The MPEG audio stream as a 16-bit RIFF WAVE (its own rate and channels; the mixer resamples).
// A first pass finds the frames (headers only), then threads decode runs of them into their place
// in the output. Each run starts a few frames early to fill Layer III's bit reservoir; Layer II
// frames (マジこい！) stand alone.
std::vector<uint8_t> decode_audio(const Bytes& audio) {
    struct Frame {
        size_t at, out; // in audio, in the output
        int samples;    // a channel
    };
    std::vector<Frame> frames;
    mp3dec_t scan;
    mp3dec_init(&scan);
    mp3dec_frame_info_t info{};
    int rate = 0, channels = 0;
    size_t pos = 0, out = 44;
    auto window = [&](size_t at) { return static_cast<int>(std::min<size_t>(audio.size() - at, 1 << 16)); };
    while (pos < audio.size()) {
        int samples = mp3dec_decode_frame(&scan, audio.data() + pos, window(pos), nullptr, &info);
        if (info.frame_bytes == 0) break; // nothing more to sync to
        size_t at = pos + info.frame_offset;
        pos += info.frame_bytes;
        if (samples <= 0) continue;
        if (!rate) {
            rate = info.hz;
            channels = info.channels;
        }
        if (info.channels != channels) continue;
        frames.push_back({at, out, samples});
        out += static_cast<size_t>(samples) * channels * 2;
    }
    if (!rate) return {};

    std::vector<uint8_t> wave(out, 0);
    auto decode = [&](size_t first, size_t last) {
        constexpr size_t Prime = 10;
        mp3dec_t dec;
        mp3dec_init(&dec);
        std::vector<int16_t> pcm(MINIMP3_MAX_SAMPLES_PER_FRAME);
        for (size_t k = first > Prime ? first - Prime : 0; k < last; ++k) {
            const Frame& f = frames[k];
            mp3dec_frame_info_t fi{};
            int samples = mp3dec_decode_frame(&dec, audio.data() + f.at, window(f.at), pcm.data(), &fi);
            if (k < first || samples <= 0 || fi.channels != channels) continue;
            std::memcpy(wave.data() + f.out, pcm.data(), static_cast<size_t>(std::min(samples, f.samples)) * channels * 2);
        }
    };
    size_t runs = std::clamp<size_t>(std::thread::hardware_concurrency(), 1, 8);
    runs = std::min(runs, std::max<size_t>(1, frames.size() / 64));
    std::vector<std::thread> threads;
    for (size_t r = 1; r < runs; ++r)
        threads.emplace_back(decode, frames.size() * r / runs, frames.size() * (r + 1) / runs);
    decode(0, frames.size() / runs);
    for (auto& t : threads) t.join();

    wave_header(wave, rate, channels);
    return wave;
}

} // namespace

std::unique_ptr<Movie> Movie::open_memory(Bytes file, const std::string& label) {
    if (file.empty()) return nullptr;
    try {
        auto movie = std::unique_ptr<Movie>(new Movie());
        const bool mpeg = file.size() >= 4 && file[0] == 0 && file[1] == 0 && file[2] == 1 && (file[3] == 0xBA || file[3] == 0xB3);
        if (!mpeg && (movie->system_ = SystemVideo::open(file))) {
            int rate = 0, channels = 0;
            std::vector<uint8_t> pcm = movie->system_->sound(rate, channels);
            if (!pcm.empty() && rate > 0 && channels > 0) {
                pcm.insert(pcm.begin(), 44, 0);
                wave_header(pcm, rate, channels);
                movie->wave_ = std::move(pcm);
            }
            movie->bgra_.assign(static_cast<size_t>(movie->width()) * movie->height() * 4, 0);
            for (size_t i = 3; i < movie->bgra_.size(); i += 4) movie->bgra_[i] = 255;
            return movie;
        }
        // Raw MPEG-1 Elementary Video Stream (starts with 00 00 01 B3 sequence header, no pack headers):
        // used by 3 battle clips in Majikoi S Effect.pac (EXE 0x54f45a opens archive entries via DirectShow).
        bool raw_es = file.size() >= 4 && file[0] == 0 && file[1] == 0 && file[2] == 1 && file[3] == 0xB3;
        if (raw_es) {
            movie->video_ = std::make_unique<Mpeg1Video>(file);
        } else {
            MpegSystemStream system(file);
            file.clear();
            file.shrink_to_fit();
            movie->wave_ = decode_audio(system.Audio);
            system.Audio.clear();
            movie->video_ = std::make_unique<Mpeg1Video>(std::move(system));
        }
        movie->bgra_.assign(static_cast<size_t>(movie->width()) * movie->height() * 4, 0);
        for (size_t i = 3; i < movie->bgra_.size(); i += 4) movie->bgra_[i] = 255; // black until the first frame
        return movie;
    } catch (const std::exception& e) {
        fprintf(stderr, "[movie] %s: %s\n", label.c_str(), e.what());
        return nullptr;
    }
}

std::unique_ptr<Movie> Movie::open(const std::string& path) {
    std::ifstream in(utf8_path(path), std::ios::binary | std::ios::ate);
    if (!in) return nullptr;
    Bytes file(static_cast<size_t>(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(file.data()), static_cast<std::streamsize>(file.size()))) return nullptr;
    return open_memory(std::move(file), path);
}

bool Movie::advance(int64_t ms) {
    if (ended_) return false;
    if (system_) {
        if (!system_->advance(ms, bgra_, ended_)) return false;
        ++serial_;
        return true;
    }
    int64_t target = static_cast<int64_t>(ms * frame_rate() / 1000) + 1; // frames that should have shown
    const MpegFrame* frame = nullptr;
    while (decoded_ < target) {
        frame = video_->Next();
        if (!frame) {
            ended_ = true;
            break;
        }
        ++decoded_;
    }
    if (!frame) return false;
    frame->ToBgra32(bgra_.data(), width() * 4, width(), height());
    ++serial_;
    return true;
}

} // namespace nexas
