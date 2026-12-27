#include "pac_archive.h"
#include "compression.h"
#include "text.h"
#include <cstring>
#include <algorithm>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace nexas {

static uint32_t read_u32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24);
}

#ifdef _WIN32
static std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring w(len, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), w.data(), len);
    return w;
}
#endif

PacArchive::~PacArchive() { unmap_file(); }

bool PacArchive::map_file(const std::string& path) {
#ifdef _WIN32
    HANDLE file = CreateFileW(utf8_to_wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    file_handle_ = file;

    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart == 0) return false;
    size_ = (size_t)size.QuadPart;

    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    if (!mapping) return false;
    mapping_handle_ = mapping;

    data_ = static_cast<const uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    return data_ != nullptr;
#else
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return false;
    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size == 0) { ::close(fd); return false; }
    size_ = (size_t)st.st_size;
    void* p = mmap(nullptr, size_, PROT_READ, MAP_PRIVATE, fd, 0);
    ::close(fd);  // the mapping stays valid after closing the descriptor
    if (p == MAP_FAILED) return false;
    data_ = static_cast<const uint8_t*>(p);
    return true;
#endif
}

void PacArchive::unmap_file() {
#ifdef _WIN32
    if (data_) UnmapViewOfFile(data_);
    if (mapping_handle_) CloseHandle(mapping_handle_);
    if (file_handle_) CloseHandle(file_handle_);
    mapping_handle_ = file_handle_ = nullptr;
#else
    if (data_) munmap(const_cast<uint8_t*>(data_), size_);
#endif
    data_ = nullptr;
    size_ = 0;
}

std::string PacEntry::file_name() const { return utf8 ? name : sjis_to_utf8(name); }

std::unique_ptr<PacArchive> PacArchive::open(const std::string& path) {
    auto arc = std::unique_ptr<PacArchive>(new PacArchive());
    if (!arc->map_file(path) || arc->size_ < 12) return nullptr;

    const uint8_t* data = arc->data_;
    size_t file_size = arc->size_;

    // Check PAC signature
    if (data[0] != 'P' || data[1] != 'A' || data[2] != 'C') return nullptr;

    // Try V1 format first (standard NeXAS PAC with header at offset 0)
    if (arc->try_open_v1(data, file_size)) {
        TextEncoding names;
        for (const auto& e : arc->entries_) names.add(e.name);
        for (auto& e : arc->entries_) e.utf8 = names.utf8();
        return arc;
    }

    // Try V0 format (older format with encrypted file names)
    arc->entries_.clear();
    if (arc->try_open_v0(data, file_size)) return arc;

    return nullptr;
}

bool PacArchive::try_open_v1(const uint8_t* data, size_t file_size) {
    if (file_size < 12) return false;

    int32_t count = (int32_t)read_u32(data + 4);
    int32_t pack_type = (int32_t)read_u32(data + 8);

    if (count <= 0 || count > 100000) return false;

    compression_ = (CompressionType)pack_type;

    // Try name_length = 0x20, then 0x40
    for (int name_len : {0x20, 0x40}) {
        if (read_index_v0(data, file_size, name_len))
            return true;
        entries_.clear();
    }

    // Try V1 index at end of file (Huffman-encoded index)
    if (file_size < 8) return false;
    uint32_t index_size = read_u32(data + file_size - 4);
    int unpacked_size = count * 0x4C;

    if (index_size >= file_size || index_size > (uint32_t)unpacked_size * 2)
        return false;

    // Read and decrypt index
    std::vector<uint8_t> index_packed(index_size);
    std::memcpy(index_packed.data(), data + file_size - 4 - index_size, index_size);
    for (auto& b : index_packed) b = ~b;

    auto index = huffman_decode(index_packed.data(), index_packed.size(), unpacked_size);
    if (index.empty()) return false;

    // Parse entries from decoded index
    entries_.clear();
    size_t pos = 0;
    for (int i = 0; i < count; ++i) {
        if (pos + 0x4C > index.size()) return false;

        PacEntry entry;
        // Name is 0x40 bytes, null-terminated Shift-JIS
        const char* name_ptr = reinterpret_cast<const char*>(index.data() + pos);
        entry.name = std::string(name_ptr, strnlen(name_ptr, 0x40));
        pos += 0x40;

        entry.offset = read_u32(index.data() + pos); pos += 4;
        entry.unpacked_size = read_u32(index.data() + pos); pos += 4;
        entry.size = read_u32(index.data() + pos); pos += 4;

        if (entry.offset + entry.size > file_size) return false;

        switch (pack_type) {
            case 1: case 2: case 3: case 6:
                entry.is_packed = true;
                break;
            case 4: case 7:
                entry.is_packed = (entry.size != entry.unpacked_size);
                break;
            default:
                entry.is_packed = false;
                break;
        }

        entries_.push_back(std::move(entry));
    }
    return !entries_.empty();
}

bool PacArchive::read_index_v0(const uint8_t* data, size_t file_size, int name_length) {
    int32_t count = (int32_t)read_u32(data + 4);
    int32_t pack_type = (int32_t)read_u32(data + 8);

    size_t entry_size = name_length + 12; // name + offset + unpacked_size + size
    size_t index_end = 12 + (size_t)count * entry_size;
    if (index_end > file_size) return false;

    size_t pos = 12;
    for (int i = 0; i < count; ++i) {
        PacEntry entry;

        const char* name_ptr = reinterpret_cast<const char*>(data + pos);
        entry.name = std::string(name_ptr, strnlen(name_ptr, name_length));
        pos += name_length;

        if (entry.name.empty()) return false;

        entry.offset = read_u32(data + pos); pos += 4;
        entry.unpacked_size = read_u32(data + pos); pos += 4;
        entry.size = read_u32(data + pos); pos += 4;

        if (entry.offset + entry.size > file_size) return false;

        switch (pack_type) {
            case 1: case 2: case 3: case 6:
                entry.is_packed = true;
                break;
            case 4: case 7:
                entry.is_packed = (entry.size != entry.unpacked_size);
                break;
            default:
                entry.is_packed = false;
                break;
        }

        entries_.push_back(std::move(entry));
    }
    return !entries_.empty();
}

bool PacArchive::try_open_v0(const uint8_t* data, size_t file_size) {
    // V0: PAC + 4-byte header_size, then entries with encrypted names
    if (file_size < 7) return false;

    uint32_t header_size = read_u32(data + 3);
    if (header_size > file_size) return false;

    compression_ = CompressionType::None;

    size_t pos = 7;
    while (pos < header_size) {
        // Read encrypted name: each byte is bitwise-NOT, terminated by 0
        std::string name;
        while (pos < file_size) {
            uint8_t c = data[pos++];
            if (c == 0) break;
            name += (char)(~c);
        }
        if (name.empty()) return false;

        if (pos + 8 > header_size) return false;

        PacEntry entry;
        entry.name = name;
        entry.offset = read_u32(data + pos) + header_size;
        pos += 4;
        entry.size = read_u32(data + pos);
        pos += 4;
        entry.unpacked_size = entry.size;
        entry.is_packed = false;

        if (entry.offset + entry.size > file_size) return false;

        entries_.push_back(std::move(entry));
    }
    return !entries_.empty();
}

std::vector<uint8_t> PacArchive::read_raw(const PacEntry& entry) const {
    if ((uint64_t)entry.offset + entry.size > size_) return {};
    return std::vector<uint8_t>(data_ + entry.offset, data_ + entry.offset + entry.size);
}

std::vector<uint8_t> PacArchive::read_entry(const PacEntry& entry) const {
    auto raw = read_raw(entry);
    if (raw.empty()) return {};

    if (!entry.is_packed) return raw;

    switch (compression_) {
        case CompressionType::Lzss:
            return lzss_decompress(raw.data(), raw.size(), entry.unpacked_size);

        case CompressionType::Huffman: {
            return huffman_decode(raw.data(), raw.size(), entry.unpacked_size);
        }

        case CompressionType::Deflate:
        case CompressionType::DeflateOrNone:
            return deflate_decompress(raw.data(), raw.size(), entry.unpacked_size);

        case CompressionType::Zstd:
        case CompressionType::ZstdOrNone:
            return zstd_decompress(raw.data(), raw.size(), entry.unpacked_size);

        default:
            return raw;
    }
}

} // namespace nexas
