#include "baldr_unit.h"

#include "baldr_reader.h"

#include <limits>

namespace nexas {
namespace {

constexpr size_t kHeaderBytes = 6 * 4; // 6 x i32 header words
// No length cap beyond the section bound, matching the exe's reader
// (0x6b7b10 appends until NUL); the section extent is the only limit.
constexpr size_t kNoStringLimit = std::numeric_limits<size_t>::max();

} // namespace

std::unique_ptr<BaldrUnitFile> BaldrUnitFile::parse(const uint8_t* data, size_t size) {
    if (!data || size < kHeaderBytes) return nullptr;

    BaldrReader head{data, size, 0};
    auto file = std::make_unique<BaldrUnitFile>();
    for (int32_t& word : file->header)
        if (!head.i32(word)) return nullptr;

    // Words 0 and 1 bound section 0; words 2..5 stay opaque. The section
    // must start at or after the header and end inside the input.
    const int32_t start_word = file->header[0];
    const int32_t end_word = file->header[1];
    if (start_word < static_cast<int32_t>(kHeaderBytes) || end_word < start_word) return nullptr;
    const size_t start = static_cast<size_t>(start_word);
    const size_t end = static_cast<size_t>(end_word);
    if (end > size) return nullptr;

    const uint8_t* gap = nullptr;
    if (!head.bytes(start - kHeaderBytes, gap)) return nullptr;
    file->pre_section.assign(gap, gap + (start - kHeaderBytes));

    BaldrReader section{data + start, end - start, 0};
    for (std::string& text : file->texts) // 0x6b7b10, byte at a time in the exe
        if (!section.cstr(kNoStringLimit, text)) return nullptr;
    for (int32_t& value : file->values) // 20 reads of 4 bytes, 0x56765f..0x5677f7
        if (!section.i32(value)) return nullptr;

    // Whatever section 0 holds past the values is unread by the exe loader;
    // keep it byte for byte rather than guessing at it.
    file->trailing.assign(section.data + section.pos, section.data + section.size);

    // The next section starts at header[1] and is bounded by header[2].
    // Loader 0x5696b0 seeks to offset-table entry 1 (0x56978c..0x569799) and
    // reads 28 fixed 8-byte elements (0x5697a5 resize to 0x1c; stride 8 in
    // 0x53f740; 0x5697b0 size 8 read via 0x6b7970) = 224 bytes. The exe does
    // not consult header[2] for that read, so require the fixed payload to
    // fit before header[2] and the input end; any bytes after the payload
    // before header[2] are kept opaque as padding. Later offsets (header[3..5])
    // are not validated here because no reader exercised here uses them.
    const int32_t next_word = file->header[2];
    if (next_word < end_word) return nullptr; // section 2 before section 1
    const size_t next = static_cast<size_t>(next_word);
    if (next > size) return nullptr;
    const size_t section1_extent = next - end;
    if (section1_extent < BaldrUnitFile::kSection1Bytes) return nullptr; // overlap or truncation

    BaldrReader section1{data + end, section1_extent, 0};
    for (BaldrUnitPair& record : file->section1)
        for (int32_t& value : record.values)
            if (!section1.i32(value)) return nullptr;
    file->section1_padding.assign(section1.data + section1.pos, section1.data + section1.size);
    return file;
}

} // namespace nexas
