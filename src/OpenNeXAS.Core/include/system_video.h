// A film in a format the core has no decoder of its own for (.mp4, .wmv, .avi: the games from about 2015 on), decoded by
// Windows. Elsewhere nothing opens one.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace nexas {

class SystemVideo {
public:
    virtual ~SystemVideo() = default;
    static std::unique_ptr<SystemVideo> open(const std::vector<uint8_t>& file); // null when Windows cannot play it

    virtual int width() const = 0;
    virtual int height() const = 0;
    virtual double frame_rate() const = 0;
    // Decodes up to the picture shown at `ms` into `bgra` (rows width * 4 bytes apart); true when it changed. `ended` is set
    // once the last one's time is over.
    virtual bool advance(int64_t ms, std::vector<uint8_t>& bgra, bool& ended) = 0;
    virtual void rewind() = 0;
    // The whole sound as 16-bit PCM; empty when there is none.
    virtual std::vector<uint8_t> sound(int& rate, int& channels) = 0;
};

} // namespace nexas
