#pragma once

#include "mpeg_video.h"
#include "system_video.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace nexas {

// A movie of the Movie folder (builtin 0x00e): an MPEG-1 system stream, its video decoded by
// Mpeg1Video (from OpenShiina) as the clock goes, its MPEG-1 audio (Layer II in マジこい！) decoded
// at once by minimp3 into a 16-bit RIFF WAVE the frontend plays as any sound. Any other kind of film
// (.mp4, .wmv) is left to the system (SystemVideo).
class Movie {
public:
    // The file (path in UTF-8); null when it cannot be read or holds no MPEG-1 video.
    static std::unique_ptr<Movie> open(const std::string& path);
    // An in-memory MPEG-1 PS or raw MPEG-1 ES stream (e.g. from Effect.pac, Majikoi S 0x003).
    static std::unique_ptr<Movie> open_memory(Bytes data, const std::string& label);

    int width() const { return system_ ? system_->width() : video_->Width(); }
    int height() const { return system_ ? system_->height() : video_->Height(); }
    double frame_rate() const { return system_ ? system_->frame_rate() : video_->FrameRate(); }

    // Decodes up to the frame shown ms after the start; true when the picture changed.
    bool advance(int64_t ms);
    bool ended() const { return ended_; }

    // The current picture as BGRA (width x height, rows width * 4 bytes apart) and a number that
    // changes with it.
    const std::vector<uint8_t>& bgra() const { return bgra_; }
    int serial() const { return serial_; }

    // The sound as a RIFF WAVE (16-bit PCM), empty when the movie has none.
    const std::vector<uint8_t>& wave() const { return wave_; }

private:
    std::unique_ptr<Mpeg1Video> video_;
    std::unique_ptr<SystemVideo> system_; // instead of video_
    std::vector<uint8_t> bgra_, wave_;
    int64_t decoded_ = 0; // frames decoded so far
    int serial_ = 0;
    bool ended_ = false;
};

} // namespace nexas
