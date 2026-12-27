#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <memory>

namespace nexas {

enum class CompressionType : int32_t {
    None           = 0,
    Lzss           = 1,
    Huffman        = 2,
    Deflate        = 3,
    DeflateOrNone  = 4,
    None2          = 5,
    Zstd           = 6,
    ZstdOrNone     = 7,
};

struct PacEntry {
    std::string name;
    uint32_t offset;
    uint32_t unpacked_size;
    uint32_t size;
    bool is_packed;
    bool utf8 = false; // the name's encoding, the same for a whole archive

    std::string file_name() const; // in UTF-8
};

class PacArchive {
public:
    ~PacArchive();

    static std::unique_ptr<PacArchive> open(const std::string& path);

    const std::vector<PacEntry>& entries() const { return entries_; }
    CompressionType compression() const { return compression_; }

    // Read raw (possibly compressed) data for an entry
    std::vector<uint8_t> read_raw(const PacEntry& entry) const;

    // Read and decompress entry data
    std::vector<uint8_t> read_entry(const PacEntry& entry) const;

private:
    PacArchive() = default;

    bool try_open_v1(const uint8_t* data, size_t file_size);
    bool try_open_v0(const uint8_t* data, size_t file_size);
    bool read_index_v0(const uint8_t* data, size_t file_size, int name_length);

    // The archive is memory-mapped rather than read into a buffer: game PACs
    // total several GB, and only the pages of entries actually read are loaded.
    bool map_file(const std::string& path);
    void unmap_file();

    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
#ifdef _WIN32
    void* file_handle_ = nullptr;
    void* mapping_handle_ = nullptr;
#endif

    std::vector<PacEntry> entries_;
    CompressionType compression_ = CompressionType::None;
};

} // namespace nexas
