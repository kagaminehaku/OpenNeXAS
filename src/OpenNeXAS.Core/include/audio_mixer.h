#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nexas {

// Software mixer for the game's sounds: Ogg Vorbis tracks (stb_vorbis) and 16-bit PCM RIFF WAVE
// ones (a movie's sound), on named channels ("bgm", "voice", "se3", "movie", …), output as
// interleaved 44.1 kHz stereo floats. The game plays and stops tracks from its thread; the
// platform's audio callback pulls samples with read() from its own.
class AudioMixer {
public:
    static constexpr int SampleRate = 44100;
    static constexpr int Channels = 2;

    AudioMixer();
    ~AudioMixer();
    AudioMixer(const AudioMixer&) = delete;
    AudioMixer& operator=(const AudioMixer&) = delete;

    // Starts a track on a channel, replacing what was playing there. False when the data cannot
    // be decoded (the channel is then left as it was).
    bool play(const std::string& channel, std::vector<uint8_t> data, float volume, bool loop, int fade_in_ms, float pitch = 1,
              int64_t loop_start_sample = 0, int64_t start_sample = 0, float start_volume = -1.0f);
    // Changes the volume of what plays on a channel over fade_ms (nothing when nothing plays).
    void set_volume(const std::string& channel, float volume, int fade_ms);
    void seek_ms(const std::string& channel, int ms);
    void set_paused(const std::string& channel, bool paused);
    void stop(const std::string& channel, int fade_out_ms);
    void stop_all();
    bool is_playing(const std::string& channel) const;
    // How many times what plays on a channel has reached its end and started again; -1 when nothing plays.
    int loops(const std::string& channel) const;
    // How far what plays on a channel has got, in ms of the source; -1 when nothing plays.
    int position_ms(const std::string& channel) const;
    void set_master(float volume);
    // Extra gain for the "bgm*" and "se*" channels: the exe lowers them while a voice sounds
    // (config rows 158 / 159, CBGM 0x41ce60 / CSE 0x420690).
    void set_duck(float bgm, float se);

    // Fills `count` floats (interleaved stereo) and returns count; finished tracks are dropped.
    int read(float* out, int count);

    class Track;

private:
    mutable std::mutex lock_;
    std::map<std::string, std::unique_ptr<Track>> tracks_;
    float master_ = 1;
    float bgm_duck_ = 1, se_duck_ = 1;
};

// The whole of an Ogg Vorbis file as interleaved floats; false when it cannot be decoded.
bool decode_vorbis(const uint8_t* data, size_t size, std::vector<float>& samples, int& channels, int& sample_rate);

} // namespace nexas
