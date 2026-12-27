#include "system_video.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <shlwapi.h>

#pragma comment(lib, "mfuuid.lib")

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#endif

namespace nexas {

#ifdef _WIN32
namespace {

template <class T>
struct Com { // releases what it holds
    T* p = nullptr;
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset() { if (p) p->Release(), p = nullptr; }
    T** out() { reset(); return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

// Media Foundation, looked up when a film is opened: some editions of Windows come without it.
struct Library {
    HRESULT(WINAPI* startup)(ULONG, DWORD) = nullptr;
    HRESULT(WINAPI* media_type)(IMFMediaType**) = nullptr;
    HRESULT(WINAPI* attributes)(IMFAttributes**, UINT32) = nullptr;
    HRESULT(WINAPI* byte_stream)(IStream*, IMFByteStream**) = nullptr;
    HRESULT(WINAPI* reader)(IMFByteStream*, IMFAttributes*, IMFSourceReader**) = nullptr;
    IStream*(WINAPI* memory_stream)(const BYTE*, UINT) = nullptr;
    bool ready = false;

    Library() {
        HMODULE plat = LoadLibraryW(L"mfplat.dll"), rw = LoadLibraryW(L"mfreadwrite.dll"), shell = LoadLibraryW(L"shlwapi.dll");
        if (!plat || !rw || !shell) return;
        auto get = [](HMODULE m, const char* name, auto& f) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(reinterpret_cast<void*>(GetProcAddress(m, name)));
            return f != nullptr;
        };
        ready = get(plat, "MFStartup", startup) && get(plat, "MFCreateMediaType", media_type) &&
                get(plat, "MFCreateAttributes", attributes) && get(plat, "MFCreateMFByteStreamOnStream", byte_stream) &&
                get(rw, "MFCreateSourceReaderFromByteStream", reader) && get(shell, "SHCreateMemStream", memory_stream) &&
                SUCCEEDED(startup(MF_VERSION, MFSTARTUP_LITE));
    }
};

const Library& library() {
    static const Library l;
    return l;
}

constexpr DWORD kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD kAudio = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);

class MfVideo final : public SystemVideo {
public:
    bool load(const std::vector<uint8_t>& file) {
        const Library& mf = library();
        if (!mf.ready || !make_reader(file, video_) || !make_reader(file, audio_)) return false;
        video_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        if (FAILED(video_->SetStreamSelection(kVideo, TRUE))) return false;
        Com<IMFMediaType> want, got;
        if (FAILED(mf.media_type(want.out()))) return false;
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        want->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        if (FAILED(video_->SetCurrentMediaType(kVideo, nullptr, want.p))) return false;
        if (FAILED(video_->GetCurrentMediaType(kVideo, got.out()))) return false;
        UINT32 w = 0, h = 0;
        if (FAILED(MFGetAttributeSize(got.p, MF_MT_FRAME_SIZE, &w, &h)) || !w || !h || w > 8192 || h > 8192) return false;
        width_ = full_width_ = static_cast<int>(w), height_ = full_height_ = static_cast<int>(h);
        MFVideoArea area{}; // the part that is meant to be seen (1080 of 1088 rows)
        if (SUCCEEDED(got->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof area, nullptr)) &&
            area.Area.cx > 0 && area.Area.cy > 0 && area.OffsetX.value >= 0 && area.OffsetY.value >= 0 &&
            area.OffsetX.value + area.Area.cx <= width_ && area.OffsetY.value + area.Area.cy <= height_) {
            left_ = area.OffsetX.value, top_ = area.OffsetY.value;
            width_ = area.Area.cx, height_ = area.Area.cy;
        }
        UINT32 frames = 0, seconds = 0;
        if (SUCCEEDED(MFGetAttributeRatio(got.p, MF_MT_FRAME_RATE, &frames, &seconds)) && frames && seconds) rate_ = double(frames) / seconds;
        UINT32 stride = 0;
        stride_ = SUCCEEDED(got->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? static_cast<INT32>(stride) : full_width_ * 4;
        return true;
    }

    int width() const override { return width_; }
    int height() const override { return height_; }
    double frame_rate() const override { return rate_; }

    ~MfVideo() override { stop(); }

    // A thread of its own decodes a few pictures ahead: one of 1080 rows takes up to 20 ms.
    bool advance(int64_t ms, std::vector<uint8_t>& bgra, bool& ended) override {
        const LONGLONG now = ms * 10000;
        if (!worker_.joinable()) worker_ = std::thread([this] { decode(); });
        bool changed = false;
        std::unique_lock<std::mutex> lock(mutex_);
        if (ready_.empty() && !over_) filled_.wait_for(lock, std::chrono::milliseconds(shown_ ? 5 : 500));
        while (!ready_.empty() && ready_.front().at <= now) {
            bgra.swap(ready_.front().pixels);
            free_.push_back(std::move(ready_.front().pixels));
            ready_.pop_front();
            changed = shown_ = true;
        }
        if (ready_.empty() && over_ && now >= end_) ended = true;
        now_ = now;
        lock.unlock();
        taken_.notify_one();
        return changed;
    }

    void rewind() override {
        stop();
        for (Picture& p : ready_) free_.push_back(std::move(p.pixels));
        ready_.clear();
        over_ = false;
        end_ = now_ = 0;
        PROPVARIANT start;
        PropVariantInit(&start);
        start.vt = VT_I8;
        video_->SetCurrentPosition(GUID_NULL, start);
    }

    std::vector<uint8_t> sound(int& rate, int& channels) override {
        std::vector<uint8_t> pcm;
        if (!audio_) return pcm;
        audio_->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        Com<IMFMediaType> want, got;
        if (FAILED(audio_->SetStreamSelection(kAudio, TRUE)) || FAILED(library().media_type(want.out()))) return pcm;
        want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        UINT32 hz = 0, count = 0;
        if (FAILED(audio_->SetCurrentMediaType(kAudio, nullptr, want.p)) || FAILED(audio_->GetCurrentMediaType(kAudio, got.out())) ||
            FAILED(got->GetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, &hz)) || FAILED(got->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &count)))
            return pcm;
        rate = static_cast<int>(hz), channels = static_cast<int>(count);
        while (true) {
            DWORD flags = 0;
            Com<IMFSample> sample;
            if (FAILED(audio_->ReadSample(kAudio, 0, nullptr, &flags, nullptr, sample.out()))) break;
            Com<IMFMediaBuffer> buffer;
            BYTE* data = nullptr;
            DWORD size = 0;
            if (sample && SUCCEEDED(sample->ConvertToContiguousBuffer(buffer.out())) && SUCCEEDED(buffer->Lock(&data, nullptr, &size))) {
                pcm.insert(pcm.end(), data, data + size);
                buffer->Unlock();
            }
            if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) break;
        }
        audio_.reset(); // the film's sound is read once
        return pcm;
    }

private:
    struct Picture { LONGLONG at; std::vector<uint8_t> pixels; };

    void stop() {
        if (!worker_.joinable()) return;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
        }
        taken_.notify_one();
        worker_.join();
        stopping_ = false;
    }

    void decode() {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        int skipped = 0;
        while (true) {
            Picture picture;
            LONGLONG now;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                taken_.wait(lock, [this] { return stopping_ || ready_.size() < 4; });
                if (stopping_) break;
                if (!free_.empty()) picture.pixels = std::move(free_.back()), free_.pop_back();
                now = now_;
            }
            DWORD flags = 0;
            LONGLONG length = 0;
            Com<IMFSample> sample;
            const bool failed = FAILED(video_->ReadSample(kVideo, 0, nullptr, &flags, &picture.at, sample.out()));
            if (sample) {
                // Pictures decoded out of order leave the first one a little late: it is shown from the start.
                if (first_ < 0) first_ = std::min<LONGLONG>(picture.at, 5000000);
                picture.at -= first_;
                if (FAILED(sample->GetSampleDuration(&length))) length = 0;
            }
            picture.pixels.resize(static_cast<size_t>(width_) * height_ * 4);
            // One that comes too late is not worth its copy, but some must be seen on a slow machine too.
            const bool late = picture.at + 1000000 < now && ++skipped < 8;
            const bool shown = sample && !late && copy(sample.p, picture.pixels);
            if (shown) skipped = 0;
            const bool last = failed || (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR));
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (sample) end_ = picture.at + length;
                if (shown) ready_.push_back(std::move(picture));
                else free_.push_back(std::move(picture.pixels));
                if (last) over_ = true;
            }
            filled_.notify_one();
            if (last) break;
        }
        CoUninitialize();
    }

    static bool make_reader(const std::vector<uint8_t>& file, Com<IMFSourceReader>& reader) {
        const Library& mf = library();
        Com<IStream> memory;
        memory.p = mf.memory_stream(file.data(), static_cast<UINT>(file.size()));
        Com<IMFByteStream> bytes;
        Com<IMFAttributes> options;
        if (!memory || FAILED(mf.byte_stream(memory.p, bytes.out())) || FAILED(mf.attributes(options.out(), 1))) return false;
        options->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE); // to RGB
        return SUCCEEDED(mf.reader(bytes.p, options.p, reader.out()));
    }

    bool copy(IMFSample* sample, std::vector<uint8_t>& bgra) {
        Com<IMFMediaBuffer> buffer;
        BYTE* data = nullptr;
        DWORD size = 0;
        if (FAILED(sample->ConvertToContiguousBuffer(buffer.out())) || FAILED(buffer->Lock(&data, nullptr, &size))) return false;
        const int pitch = std::abs(stride_);
        const bool whole = size >= static_cast<DWORD>(pitch) * full_height_;
        if (whole)
            for (int y = 0; y < height_; ++y) {
                const int row = stride_ < 0 ? full_height_ - 1 - (top_ + y) : top_ + y;
                uint8_t* to = bgra.data() + static_cast<size_t>(y) * width_ * 4;
                std::memcpy(to, data + static_cast<size_t>(row) * pitch + left_ * 4, static_cast<size_t>(width_) * 4);
                for (int x = 3; x < width_ * 4; x += 4) to[x] = 255;
            }
        buffer->Unlock();
        return whole;
    }

    Com<IMFSourceReader> video_, audio_;
    std::thread worker_;
    std::mutex mutex_; // over the fields down to stopping_
    std::condition_variable taken_, filled_;
    std::deque<Picture> ready_; // decoded, but their time has not come
    std::vector<std::vector<uint8_t>> free_;
    LONGLONG end_ = 0, now_ = 0;
    bool over_ = false, stopping_ = false;
    LONGLONG first_ = -1; // the worker's
    bool shown_ = false;
    int width_ = 0, height_ = 0, full_width_ = 0, full_height_ = 0, left_ = 0, top_ = 0, stride_ = 0;
    double rate_ = 30;
};

} // namespace

std::unique_ptr<SystemVideo> SystemVideo::open(const std::vector<uint8_t>& file) {
    // The objects are used from the thread that opens the film and from the game's: both in the free-threaded apartment
    // unless the thread has one already, which stays.
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    auto video = std::make_unique<MfVideo>();
    if (file.empty() || !video->load(file)) return nullptr;
    return video;
}
#else
std::unique_ptr<SystemVideo> SystemVideo::open(const std::vector<uint8_t>&) { return nullptr; }
#endif

} // namespace nexas
