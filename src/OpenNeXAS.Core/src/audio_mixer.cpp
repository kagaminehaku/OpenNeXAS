#include "audio_mixer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis/stb_vorbis.c"

namespace nexas {

namespace {

// Samples as floats in -1..1, interleaved.
class Source {
public:
    virtual ~Source() = default;
    virtual int channels() const = 0;
    virtual int sample_rate() const = 0;
    // Up to `count` floats; 0 at the end.
    virtual int read(float* out, int count) = 0;
    virtual void rewind() = 0;
    virtual void seek_sample(int64_t sample) = 0;
};

class VorbisSource : public Source {
public:
    explicit VorbisSource(std::vector<uint8_t> data) : data_(std::move(data)) {
        int error = 0;
        vorbis_ = stb_vorbis_open_memory(data_.data(), static_cast<int>(data_.size()), &error, nullptr);
        if (vorbis_) info_ = stb_vorbis_get_info(vorbis_);
    }
    ~VorbisSource() override {
        if (vorbis_) stb_vorbis_close(vorbis_);
    }
    bool ok() const { return vorbis_ && info_.channels > 0 && info_.sample_rate > 0; }
    int channels() const override { return info_.channels; }
    int sample_rate() const override { return static_cast<int>(info_.sample_rate); }
    int read(float* out, int count) override {
        return stb_vorbis_get_samples_float_interleaved(vorbis_, info_.channels, out, count) * info_.channels;
    }
    void rewind() override { stb_vorbis_seek_start(vorbis_); }
    void seek_sample(int64_t sample) override {
        if (sample <= 0 || !stb_vorbis_seek(vorbis_, static_cast<unsigned int>(sample)))
            stb_vorbis_seek_start(vorbis_);
    }

private:
    std::vector<uint8_t> data_;
    stb_vorbis* vorbis_ = nullptr;
    stb_vorbis_info info_{};
};

// A RIFF WAVE decoder supporting 8/16-bit PCM (tag 1), MS ADPCM (tag 2, matching まじこい.exe
// CWaveDecodeADPCM 0x4fea30), and IMA/DVI ADPCM (tag 0x11).
class WaveSource : public Source {
public:
    explicit WaveSource(std::vector<uint8_t> data) : data_(std::move(data)) {
        const uint8_t* d = data_.data();
        auto u16 = [&](size_t o) { return static_cast<int>(d[o] | (d[o + 1] << 8)); };
        auto s16 = [&](size_t o) { return static_cast<int16_t>(d[o] | (d[o + 1] << 8)); };
        auto u32 = [&](size_t o) {
            return static_cast<uint32_t>(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) |
                                         (static_cast<uint32_t>(d[o + 3]) << 24));
        };
        int format = 0, bits = 0, block_align = 0, samples_per_block = 0;
        std::vector<std::pair<int, int>> ms_coeffs = {
            {256, 0}, {512, -256}, {0, 0}, {192, 64}, {240, 0}, {460, -208}, {392, -232},
        };
        size_t pos = 12;
        while (pos + 8 <= data_.size()) {
            uint32_t size = u32(pos + 4);
            if (memcmp(d + pos, "fmt ", 4) == 0 && pos + 24 <= data_.size()) {
                format = u16(pos + 8);
                channels_ = u16(pos + 10);
                rate_ = static_cast<int>(u32(pos + 12));
                block_align = u16(pos + 20);
                bits = u16(pos + 22);
                if (format == 2 && pos + 28 <= data_.size()) {
                    samples_per_block = u16(pos + 26);
                    if (pos + 30 <= data_.size()) {
                        int ncoef = u16(pos + 28);
                        if (ncoef > 0 && ncoef <= 32 && pos + 30 + static_cast<size_t>(ncoef) * 4 <= data_.size()) {
                            ms_coeffs.clear();
                            for (int c = 0; c < ncoef; ++c)
                                ms_coeffs.push_back({s16(pos + 30 + c * 4), s16(pos + 32 + c * 4)});
                        }
                    }
                } else if (format == 0x11 && pos + 28 <= data_.size()) {
                    samples_per_block = u16(pos + 26);
                }
            } else if (memcmp(d + pos, "data", 4) == 0) {
                start_ = pos + 8;
                end_ = std::min<size_t>(data_.size(), start_ + size);
                break;
            }
            pos += 8 + static_cast<size_t>(size) + (size & 1);
        }
        if (channels_ <= 0 || channels_ > 2 || rate_ <= 0 || end_ <= start_) return;
        if (format == 1 && (bits == 16 || bits == 8)) {
            bits_ = bits;
            pos_ = start_;
            ok_ = true;
        } else if (format == 2 && block_align >= 7 * channels_) {
            decode_ms_adpcm(d + start_, end_ - start_, block_align, samples_per_block, ms_coeffs);
            ok_ = !decoded_.empty();
        } else if (format == 0x11 && block_align >= 4 * channels_) {
            decode_ima_adpcm(d + start_, end_ - start_, block_align, samples_per_block);
            ok_ = !decoded_.empty();
        }
    }
    bool ok() const { return ok_; }
    int channels() const override { return channels_; }
    int sample_rate() const override { return rate_; }
    int read(float* out, int count) override {
        if (!decoded_.empty()) {
            int n = static_cast<int>(std::min<size_t>(count, decoded_.size() - decoded_pos_));
            if (n > 0) {
                std::memcpy(out, decoded_.data() + decoded_pos_, static_cast<size_t>(n) * sizeof(float));
                decoded_pos_ += static_cast<size_t>(n);
            }
            return n;
        }
        if (bits_ == 8) {
            int n = static_cast<int>(std::min<size_t>(count, end_ - pos_));
            for (int i = 0; i < n; ++i, ++pos_) out[i] = (static_cast<int>(data_[pos_]) - 128) / 128.0f;
            return n;
        }
        int n = static_cast<int>(std::min<size_t>(count, (end_ - pos_) / 2));
        for (int i = 0; i < n; i++, pos_ += 2)
            out[i] = static_cast<int16_t>(data_[pos_] | (data_[pos_ + 1] << 8)) / 32768.0f;
        return n;
    }
    void rewind() override {
        pos_ = start_;
        decoded_pos_ = 0;
    }
    void seek_sample(int64_t sample) override {
        int64_t s = std::max<int64_t>(0, sample);
        if (!decoded_.empty()) {
            decoded_pos_ = std::min(decoded_.size(), static_cast<size_t>(s) * static_cast<size_t>(channels_));
            return;
        }
        size_t bytes_per_frame = static_cast<size_t>(channels_) * static_cast<size_t>(bits_ / 8);
        size_t off = static_cast<size_t>(s) * bytes_per_frame;
        pos_ = (off < end_ - start_) ? (start_ + off) : start_;
    }

private:
    void decode_ms_adpcm(const uint8_t* src, size_t len, int block_align, int samples_per_block,
                         const std::vector<std::pair<int, int>>& coeffs) {
        static constexpr int kAdapt[16] = {230, 230, 230, 230, 307, 409, 512, 614,
                                           768, 614, 512, 409, 307, 230, 230, 230};
        if (coeffs.empty()) return;
        const int ch = channels_;
        const int hdr = 7 * ch;
        const int max_spb = samples_per_block > 0 ? samples_per_block : ((block_align - hdr) * 2 / ch + 2);
        decoded_.reserve((len / static_cast<size_t>(block_align) + 1) * static_cast<size_t>(max_spb * ch));
        for (size_t off = 0; off + static_cast<size_t>(hdr) <= len; off += static_cast<size_t>(block_align)) {
            const uint8_t* b = src + off;
            size_t blen = std::min<size_t>(static_cast<size_t>(block_align), len - off);
            int pred[2] = {}, delta[2] = {}, s1[2] = {}, s2[2] = {};
            size_t p = 0;
            for (int c = 0; c < ch; ++c) pred[c] = std::clamp<int>(b[p++], 0, static_cast<int>(coeffs.size()) - 1);
            for (int c = 0; c < ch; ++c, p += 2) delta[c] = static_cast<int16_t>(b[p] | (b[p + 1] << 8));
            for (int c = 0; c < ch; ++c, p += 2) s1[c] = static_cast<int16_t>(b[p] | (b[p + 1] << 8));
            for (int c = 0; c < ch; ++c, p += 2) s2[c] = static_cast<int16_t>(b[p] | (b[p + 1] << 8));
            for (int c = 0; c < ch; ++c) decoded_.push_back(s2[c] / 32768.0f);
            for (int c = 0; c < ch; ++c) decoded_.push_back(s1[c] / 32768.0f);
            auto step = [&](int c, int nibble) -> int16_t {
                int sn = (nibble & 8) ? (nibble - 16) : nibble;
                int v = ((s1[c] * coeffs[pred[c]].first + s2[c] * coeffs[pred[c]].second) >> 8) + sn * delta[c];
                v = std::clamp(v, -32768, 32767);
                s2[c] = s1[c];
                s1[c] = v;
                delta[c] = std::max(16, (kAdapt[nibble] * delta[c]) >> 8);
                return static_cast<int16_t>(v);
            };
            int emitted = 2;
            int cur_ch = 0;
            while (p < blen && emitted < max_spb) {
                uint8_t byte = b[p++];
                int hi = (byte >> 4) & 0xf, lo = byte & 0xf;
                decoded_.push_back(step(cur_ch, hi) / 32768.0f);
                cur_ch = (cur_ch + 1) % ch;
                if (cur_ch == 0) ++emitted;
                if (emitted >= max_spb) break;
                decoded_.push_back(step(cur_ch, lo) / 32768.0f);
                cur_ch = (cur_ch + 1) % ch;
                if (cur_ch == 0) ++emitted;
            }
        }
    }

    void decode_ima_adpcm(const uint8_t* src, size_t len, int block_align, int samples_per_block) {
        static constexpr int kIndex[16] = {-1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8};
        static constexpr int kStep[89] = {
            7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
            31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
            130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
            544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
            2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
            9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
        const int ch = channels_;
        const int hdr = 4 * ch;
        const int max_spb = samples_per_block > 0 ? samples_per_block : ((block_align - hdr) * 2 / ch + 1);
        decoded_.reserve((len / static_cast<size_t>(block_align) + 1) * static_cast<size_t>(max_spb * ch));
        for (size_t off = 0; off + static_cast<size_t>(hdr) <= len; off += static_cast<size_t>(block_align)) {
            const uint8_t* b = src + off;
            size_t blen = std::min<size_t>(static_cast<size_t>(block_align), len - off);
            int pred[2] = {}, idx[2] = {};
            for (int c = 0; c < ch; ++c) {
                pred[c] = static_cast<int16_t>(b[c * 4] | (b[c * 4 + 1] << 8));
                idx[c] = std::clamp<int>(b[c * 4 + 2], 0, 88);
                decoded_.push_back(pred[c] / 32768.0f);
            }
            auto step = [&](int c, int nib) -> float {
                int s = kStep[idx[c]];
                int diff = s >> 3;
                if (nib & 1) diff += s >> 2;
                if (nib & 2) diff += s >> 1;
                if (nib & 4) diff += s;
                pred[c] = std::clamp(pred[c] + ((nib & 8) ? -diff : diff), -32768, 32767);
                idx[c] = std::clamp(idx[c] + kIndex[nib], 0, 88);
                return pred[c] / 32768.0f;
            };
            size_t p = static_cast<size_t>(hdr);
            int emitted = 1;
            if (ch == 1) {
                while (p < blen && emitted < max_spb) {
                    uint8_t byte = b[p++];
                    decoded_.push_back(step(0, byte & 0xf));
                    if (++emitted >= max_spb) break;
                    decoded_.push_back(step(0, (byte >> 4) & 0xf));
                    ++emitted;
                }
            } else {
                while (p + 8 <= blen && emitted < max_spb) {
                    float l[8], r[8];
                    for (int k = 0; k < 4; ++k) {
                        l[k * 2] = step(0, b[p + k] & 0xf);
                        l[k * 2 + 1] = step(0, (b[p + k] >> 4) & 0xf);
                        r[k * 2] = step(1, b[p + 4 + k] & 0xf);
                        r[k * 2 + 1] = step(1, (b[p + 4 + k] >> 4) & 0xf);
                    }
                    p += 8;
                    for (int k = 0; k < 8 && emitted < max_spb; ++k, ++emitted) {
                        decoded_.push_back(l[k]);
                        decoded_.push_back(r[k]);
                    }
                }
            }
        }
    }

    std::vector<uint8_t> data_;
    std::vector<float> decoded_;
    size_t start_ = 0, end_ = 0, pos_ = 0, decoded_pos_ = 0;
    int channels_ = 0, rate_ = 0, bits_ = 16;
    bool ok_ = false;
};

} // namespace

// A playing sound: resampled to the output rate by linear interpolation, with a volume that can
// glide to a new value and a gain for fading in and out.
class AudioMixer::Track {
public:
    static std::unique_ptr<Track> open(std::vector<uint8_t> data, float volume, bool loop, int fade_in_ms, float pitch,
                                       int64_t loop_start_sample = 0, int64_t start_sample = 0, float start_volume = -1.0f) {
        std::unique_ptr<Source> source;
        bool wave = data.size() > 12 && memcmp(data.data(), "RIFF", 4) == 0;
        if (wave) {
            auto s = std::make_unique<WaveSource>(std::move(data));
            if (!s->ok()) return nullptr;
            source = std::move(s);
        } else {
            auto s = std::make_unique<VorbisSource>(std::move(data));
            if (!s->ok()) return nullptr;
            source = std::move(s);
        }
        auto t = std::unique_ptr<Track>(new Track(std::move(source), volume, loop, fade_in_ms, loop_start_sample, start_sample, start_volume));
        if (pitch > 0) t->step_ *= pitch; // played faster / slower (SetFrequency(rate × pitch))
        return t;
    }

    void seek_ms(int ms) {
        int64_t sample = std::max<int64_t>(0, static_cast<int64_t>(ms) * source_->sample_rate() / 1000);
        source_->seek_sample(sample);
        chunk_length_ = chunk_pos_ = 0;
        frac_ = 0;
        played_ = static_cast<double>(sample);
        ended_ = false;
        read_frame(cur_l_, cur_r_);
        read_frame(next_l_, next_r_);
    }

    void set_volume(float volume, int fade_ms) {
        volume_target_ = volume;
        if (fade_ms <= 0) volume_ = volume;
        else volume_step_ = std::fabs(volume - volume_) / std::max(1.0f, fade_ms * SampleRate / 1000.0f);
    }

    void set_paused(bool paused) { paused_ = paused; }

    int loops() const { return loops_; }
    // Source frames played, as ms of the source (the voice position 0x43bef0 compares).
    int position_ms() const { return static_cast<int>(played_ * 1000.0 / std::max(1, source_->sample_rate())); }

    void fade_out(int ms) {
        gain_target_ = 0;
        gain_step_ = 1.0f / std::max(1.0f, ms * SampleRate / 1000.0f);
    }

    // False once the track has finished and can be dropped.
    bool mix_into(float* buffer, int count, float master) {
        if (paused_) return !ended_;
        for (int i = 0; i + 1 < count; i += 2) {
            if (ended_) return false;
            if (volume_ != volume_target_)
                volume_ = volume_ < volume_target_ ? std::min(volume_target_, volume_ + volume_step_)
                                                   : std::max(volume_target_, volume_ - volume_step_);
            float vol = volume_ * master;
            if (gain_ != gain_target_) {
                gain_ = gain_ < gain_target_ ? std::min(gain_target_, gain_ + gain_step_)
                                             : std::max(gain_target_, gain_ - gain_step_);
                if (gain_ <= 0 && gain_target_ <= 0) return false;
            }
            float f = static_cast<float>(frac_);
            float g = vol * gain_;
            buffer[i] += (cur_l_ + (next_l_ - cur_l_) * f) * g;
            buffer[i + 1] += (cur_r_ + (next_r_ - cur_r_) * f) * g;
            frac_ += step_;
            played_ += step_;
            while (frac_ >= 1.0) {
                frac_ -= 1.0;
                cur_l_ = next_l_;
                cur_r_ = next_r_;
                read_frame(next_l_, next_r_);
            }
        }
        return !ended_;
    }

private:
    Track(std::unique_ptr<Source> source, float volume, bool loop, int fade_in_ms,
          int64_t loop_start_sample, int64_t start_sample, float start_volume)
        : source_(std::move(source)), loop_(loop), loop_start_(std::max<int64_t>(0, loop_start_sample)) {
        channels_ = std::max(1, source_->channels());
        step_ = static_cast<double>(source_->sample_rate()) / SampleRate;
        volume_ = volume_target_ = volume;
        chunk_.resize(4096 * static_cast<size_t>(channels_));
        gain_target_ = 1;
        if (fade_in_ms > 0) {
            if (start_volume >= 0.0f) {
                gain_ = 1;
                volume_ = start_volume;
                volume_target_ = volume;
                volume_step_ = std::fabs(volume - start_volume) / std::max(1.0f, fade_in_ms * SampleRate / 1000.0f);
            } else {
                gain_ = 0;
                gain_step_ = 1.0f / (fade_in_ms * SampleRate / 1000.0f);
            }
        } else {
            gain_ = 1;
        }
        if (start_sample > 0) {
            source_->seek_sample(start_sample);
            played_ = static_cast<double>(start_sample);
        }
        read_frame(cur_l_, cur_r_);
        read_frame(next_l_, next_r_);
    }

    bool read_frame(float& left, float& right) {
        if (chunk_pos_ >= chunk_length_) {
            chunk_length_ = source_->read(chunk_.data(), static_cast<int>(chunk_.size()));
            chunk_pos_ = 0;
            if (chunk_length_ <= 0 && loop_) {
                ++loops_;
                if (loop_start_ > 0) source_->seek_sample(loop_start_);
                else source_->rewind();
                chunk_length_ = source_->read(chunk_.data(), static_cast<int>(chunk_.size()));
            }
            if (chunk_length_ <= 0) {
                left = right = 0;
                ended_ = true;
                return false;
            }
        }
        left = chunk_[chunk_pos_];
        right = channels_ > 1 ? chunk_[chunk_pos_ + 1] : left;
        chunk_pos_ += channels_;
        return true;
    }

    std::unique_ptr<Source> source_;
    int channels_ = 1;
    double step_ = 1;
    bool loop_ = false;
    int64_t loop_start_ = 0;
    float volume_ = 1, volume_target_ = 1, volume_step_ = 0;
    std::vector<float> chunk_;
    int chunk_length_ = 0, chunk_pos_ = 0;
    float cur_l_ = 0, cur_r_ = 0, next_l_ = 0, next_r_ = 0;
    double frac_ = 0;
    bool ended_ = false;
    bool paused_ = false;
    int loops_ = 0; // times the end was reached and the track went round again
    double played_ = 0;
    float gain_ = 1, gain_target_ = 1, gain_step_ = 0;
};

AudioMixer::AudioMixer() = default;
AudioMixer::~AudioMixer() = default;

bool AudioMixer::play(const std::string& channel, std::vector<uint8_t> data, float volume, bool loop, int fade_in_ms,
                      float pitch, int64_t loop_start_sample, int64_t start_sample, float start_volume) {
    auto track = Track::open(std::move(data), volume, loop, fade_in_ms, pitch, loop_start_sample, start_sample, start_volume); // decoded outside the lock
    if (!track) return false;
    std::unique_ptr<Track> old;
    {
        std::lock_guard<std::mutex> g(lock_);
        auto& slot = tracks_[channel];
        old = std::move(slot);
        slot = std::move(track);
    }
    return true;
}

void AudioMixer::set_volume(const std::string& channel, float volume, int fade_ms) {
    std::lock_guard<std::mutex> g(lock_);
    auto it = tracks_.find(channel);
    if (it != tracks_.end()) it->second->set_volume(volume, fade_ms);
}

void AudioMixer::seek_ms(const std::string& channel, int ms) {
    std::lock_guard<std::mutex> g(lock_);
    auto it = tracks_.find(channel);
    if (it != tracks_.end()) it->second->seek_ms(ms);
}

void AudioMixer::set_paused(const std::string& channel, bool paused) {
    std::lock_guard<std::mutex> g(lock_);
    auto it = tracks_.find(channel);
    if (it != tracks_.end()) it->second->set_paused(paused);
}

void AudioMixer::stop(const std::string& channel, int fade_out_ms) {
    std::unique_ptr<Track> old;
    std::lock_guard<std::mutex> g(lock_);
    auto it = tracks_.find(channel);
    if (it == tracks_.end()) return;
    if (fade_out_ms <= 0) {
        old = std::move(it->second);
        tracks_.erase(it);
    } else {
        it->second->fade_out(fade_out_ms);
    }
}

void AudioMixer::stop_all() {
    std::map<std::string, std::unique_ptr<Track>> old;
    std::lock_guard<std::mutex> g(lock_);
    old.swap(tracks_);
}

int AudioMixer::position_ms(const std::string& channel) const {
    std::lock_guard<std::mutex> g(lock_);
    auto it = tracks_.find(channel);
    return it == tracks_.end() ? -1 : it->second->position_ms();
}

int AudioMixer::loops(const std::string& channel) const {
    std::lock_guard<std::mutex> g(lock_);
    auto it = tracks_.find(channel);
    return it == tracks_.end() ? -1 : it->second->loops();
}

bool AudioMixer::is_playing(const std::string& channel) const {
    std::lock_guard<std::mutex> g(lock_);
    return tracks_.count(channel) != 0;
}

void AudioMixer::set_master(float volume) {
    std::lock_guard<std::mutex> g(lock_);
    master_ = volume;
}

void AudioMixer::set_duck(float bgm, float se) {
    std::lock_guard<std::mutex> g(lock_);
    bgm_duck_ = bgm;
    se_duck_ = se;
}

int AudioMixer::read(float* out, int count) {
    if (!out || count <= 0) return 0;
    std::fill(out, out + count, 0.0f);
    {
        std::lock_guard<std::mutex> g(lock_);
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            const std::string& name = it->first;
            float duck = name.rfind("bgm", 0) == 0 ? bgm_duck_ : name.rfind("se", 0) == 0 ? se_duck_ : 1.0f;
            if (it->second->mix_into(out, count, master_ * duck)) ++it;
            else it = tracks_.erase(it);
        }
    }
    for (int i = 0; i < count; i++) out[i] = std::clamp(out[i], -1.0f, 1.0f);
    return count;
}

bool decode_vorbis(const uint8_t* data, size_t size, std::vector<float>& samples, int& channels, int& sample_rate) {
    samples.clear();
    VorbisSource source(std::vector<uint8_t>(data, data + size));
    if (!source.ok()) return false;
    channels = source.channels();
    sample_rate = source.sample_rate();
    std::vector<float> chunk(4096 * static_cast<size_t>(channels));
    for (int n; (n = source.read(chunk.data(), static_cast<int>(chunk.size()))) > 0;)
        samples.insert(samples.end(), chunk.begin(), chunk.begin() + n);
    return true;
}

} // namespace nexas
