#include "../include/pac_archive.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <string>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

static void hex_dump(const uint8_t* data, size_t len, size_t max_bytes = 512) {
    size_t show = std::min(len, max_bytes);
    for (size_t i = 0; i < show; i += 16) {
        printf("  %06zx: ", i);
        for (size_t j = 0; j < 16 && i + j < show; j++)
            printf("%02x ", data[i + j]);
        for (size_t j = show - i; j < 16; j++)
            printf("   ");
        printf(" ");
        for (size_t j = 0; j < 16 && i + j < show; j++) {
            uint8_t c = data[i + j];
            printf("%c", (c >= 0x20 && c < 0x7f) ? c : '.');
        }
        printf("\n");
    }
    if (show < len)
        printf("  ... (%zu more bytes)\n", len - show);
}

#ifdef _WIN32
static std::string wide_to_utf8(const wchar_t* w) {
    int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string s(len - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), len, nullptr, nullptr);
    return s;
}
#endif

static std::string make_path(const wchar_t* dir, const char* file) {
#ifdef _WIN32
    std::string d = wide_to_utf8(dir);
#else
    std::string d(dir, dir + wcslen(dir));
#endif
    return d + "\\" + file;
}

int wmain() {
    const wchar_t* game_dir = L"E:\\NeXAS\\\u30DE\u30B8\u3053\u3044\uFF01";

    // Debug: verify the path works
    {
        std::string test_path = make_path(game_dir, "Script.pac");
        printf("DEBUG path: %s\n", test_path.c_str());
        printf("DEBUG path len: %zu\n", test_path.size());
        // Also try opening directly with wide path
        std::wstring wpath = std::wstring(game_dir) + L"\\Script.pac";
        HANDLE hf = CreateFileW(wpath.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (hf != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER sz;
            GetFileSizeEx(hf, &sz);
            printf("DEBUG Win32 open OK, size=%lld\n", sz.QuadPart);
            CloseHandle(hf);
        } else {
            printf("DEBUG Win32 open FAILED, err=%lu\n", GetLastError());
            // Try listing the directory
            WIN32_FIND_DATAW fd;
            std::wstring pattern = std::wstring(game_dir) + L"\\*.pac";
            HANDLE hFind = FindFirstFileW(pattern.c_str(), &fd);
            if (hFind != INVALID_HANDLE_VALUE) {
                do {
                    wprintf(L"  Found: %s\n", fd.cFileName);
                } while (FindNextFileW(hFind, &fd));
                FindClose(hFind);
            } else {
                printf("DEBUG FindFirstFile also failed, err=%lu\n", GetLastError());
                // Try parent dir
                std::wstring parent = L"E:\\NeXAS\\*";
                hFind = FindFirstFileW(parent.c_str(), &fd);
                if (hFind != INVALID_HANDLE_VALUE) {
                    do {
                        wprintf(L"  E:\\NeXAS\\%s\n", fd.cFileName);
                    } while (FindNextFileW(hFind, &fd));
                    FindClose(hFind);
                }
            }
        }
        printf("\n");
    }

    const char* pac_names[] = {
        "Script.pac", "Visual.pac", "System.pac", "Config.pac",
        "Stand.pac", "Face.pac", "Bgm.pac", "Se.pac",
    };

    for (auto name : pac_names) {
        std::string path = make_path(game_dir, name);
        printf("========================================\n");
        printf("Opening: %s\n", name);
        auto arc = nexas::PacArchive::open(path);
        if (!arc) {
            printf("FAILED to open\n\n");
            continue;
        }

        auto& entries = arc->entries();
        printf("Entries: %zu, compression: %d\n", entries.size(), (int)arc->compression());

        int show_entries = std::min((int)entries.size(), 30);
        for (int i = 0; i < show_entries; i++) {
            auto& e = entries[i];
            printf("  [%3d] %-40s off=0x%08x size=%8u unpacked=%8u packed=%d\n",
                   i, e.name.c_str(), e.offset, e.size, e.unpacked_size, e.is_packed ? 1 : 0);
        }
        if ((int)entries.size() > show_entries)
            printf("  ... and %d more\n", (int)entries.size() - show_entries);

        // For Script.pac, dump first 3 entries' binary content
        if (strcmp(name, "Script.pac") == 0) {
            int dump_count = std::min((int)entries.size(), 3);
            for (int i = 0; i < dump_count; i++) {
                printf("\n--- Entry %d: %s ---\n", i, entries[i].name.c_str());
                try {
                    auto data = arc->read_entry(entries[i]);
                    printf("Decompressed size: %zu bytes\n", data.size());
                    if (!data.empty()) {
                        printf("First 512 bytes:\n");
                        hex_dump(data.data(), data.size(), 512);

                        if (data.size() > 256) {
                            printf("\nLast 256 bytes:\n");
                            size_t tail = data.size() > 256 ? data.size() - 256 : 0;
                            hex_dump(data.data() + tail, data.size() - tail, 256);
                        }
                    }
                } catch (const std::exception& ex) {
                    printf("Read failed: %s\n", ex.what());
                }
            }
        }

        // For Config.pac, dump first entry (game config)
        if (strcmp(name, "Config.pac") == 0 && !entries.empty()) {
            printf("\n--- Config entry 0: %s ---\n", entries[0].name.c_str());
            try {
                auto data = arc->read_entry(entries[0]);
                printf("Size: %zu bytes\n", data.size());
                hex_dump(data.data(), data.size(), 2048);
            } catch (...) {
                printf("Read failed\n");
            }
        }

        printf("\n");
    }

    return 0;
}
