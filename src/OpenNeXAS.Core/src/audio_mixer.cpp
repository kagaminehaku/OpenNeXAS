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

private:
    std::vector<uint8_t> data_;
    stb_vorbis* vorbis_ = nullptr;
    stb_vorbis_info info_{};
};

// A RIFF WAVE of 16-bit PCM ("fmt " then "data").
class WaveSource : public Source {
public:
    explicit WaveSource(std::vector<uint8_t> data) : data_(std::move(data)) {
        const uint8_t* d = data_.data();
        auto u16 = [&](size_t o) { return static_cast<int>(d[o] | (d[o + 1] << 8)); };
        auto u32 = [&](size_t o) { return static_cast<uint32_t>(d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (static_cast<uint32_t>(d[o + 3]) << 24)); };
        size_t pos = 12;
        while (pos + 8 <= data_.size()) {
            uint32_t size = u32(pos + 4);
            if (memcmp(d + pos, "fmt ", 4) == 0 && pos + 24 <= data_.size()) {
                if (u16(pos + 8) != 1 || u16(pos + 22) != 16) return; // not 16-bit PCM
                channels_ = u16(pos + 10);
                rate_ = static_cast<int>(u32(pos + 12));
            } else if (memcmp(d + pos, "data", 4) == 0) {
                start_ = pos + 8;
                end_ = std::min<size_t>(data_.size(), start_ + size);
                break;
            }
            pos += 8 + static_cast<size_t>(size) + (size & 1);
        }
        pos_ = start_;
    }
    bool ok() const { return channels_ > 0 && rate_ > 0 && end_ > start_; }
    int channels() const override { return channels_; }
    int sample_rate() const override { return rate_; }
    int read(float* out, int count) override {
        int n = static_cast<int>(std::min<size_t>(count, (end_ - pos_) / 2));
        for (int i = 0; i < n; i++, pos_ += 2)
            out[i] = static_cast<int16_t>(data_[pos_] | (data_[pos_ + 1] << 8)) / 32768.0f;
        return n;
    }
    void rewind() override { pos_ = start_; }

private:
    std::vector<uint8_t> data_;
    size_t start_ = 0, end_ = 0, pos_ = 0;
    int channels_ = 0, rate_ = 0;
};

} // namespace

// A playing sound: resampled to the output rate by linear interpolation, with a volume that can
// glide to a new value and a gain for fading in and out.
class AudioMixer::Track {
public:
    static std::unique_ptr<Track> open(std::vector<uint8_t> data, float volume, bool loop, int fade_in_ms) {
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
        return std::unique_ptr<Track>(new Track(std::move(source), volume, loop, fade_in_ms));
    }

    void set_volume(float volume, int fade_ms) {
        volume_target_ = volume;
        if (fade_ms <= 0) volume_ = volume;
        else volume_step_ = std::fabs(volume - volume_) / std::max(1.0f, fade_ms * SampleRate / 1000.0f);
    }

    int loops() const { return loops_; }

    void fade_out(int ms) {
        gain_target_ = 0;
        gain_step_ = 1.0f / std::max(1.0f, ms * SampleRate / 1000.0f);
    }

    // False once the track has finished and can be dropped.
    bool mix_into(float* buffer, int count, float master) {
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
    Track(std::unique_ptr<Source> source, float volume, bool loop, int fade_in_ms)
        : source_(std::move(source)), loop_(loop) {
        channels_ = std::max(1, source_->channels());
        step_ = static_cast<double>(source_->sample_rate()) / SampleRate;
        volume_ = volume_target_ = volume;
        chunk_.resize(4096 * static_cast<size_t>(channels_));
        gain_target_ = 1;
        if (fade_in_ms > 0) {
            gain_ = 0;
            gain_step_ = 1.0f / (fade_in_ms * SampleRate / 1000.0f);
        } else {
            gain_ = 1;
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
                source_->rewind();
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
    float volume_ = 1, volume_target_ = 1, volume_step_ = 0;
    std::vector<float> chunk_;
    int chunk_length_ = 0, chunk_pos_ = 0;
    float cur_l_ = 0, cur_r_ = 0, next_l_ = 0, next_r_ = 0;
    double frac_ = 0;
    bool ended_ = false;
    int loops_ = 0; // times the end was reached and the track went round again
    float gain_ = 1, gain_target_ = 1, gain_step_ = 0;
};

AudioMixer::AudioMixer() = default;
AudioMixer::~AudioMixer() = default;

bool AudioMixer::play(const std::string& channel, std::vector<uint8_t> data, float volume, bool loop, int fade_in_ms) {
    auto track = Track::open(std::move(data), volume, loop, fade_in_ms); // decoded outside the lock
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

int AudioMixer::read(float* out, int count) {
    if (!out || count <= 0) return 0;
    std::fill(out, out + count, 0.0f);
    {
        std::lock_guard<std::mutex> g(lock_);
        for (auto it = tracks_.begin(); it != tracks_.end();) {
            if (it->second->mix_into(out, count, master_)) ++it;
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
