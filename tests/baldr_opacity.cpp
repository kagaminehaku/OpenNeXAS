// Standalone check for the BALDR SKY window-opacity default (row 150).
//
// Dive1 (BaldrSky.exe) defaults routine 0x58d7e0 sets the row-150 variable
// [0x833d00] to 32 at 0x58d913 and then to 16 at 0x58dbbe, so a fresh
// BALDR SKY start has opacity 16/32 = 0.5. Other generations keep the
// player-wide default 1.0 (32/32). An explicit saved WindowOpacity (any
// value, including 1.0) must never be overridden by the profile default.
//
// Build (from the repo root, no CMake involved; links the real core TUs
// settings/profile use, so GameProfile is the actual implementation):
//   c++ -std=c++17 -Wall -Wextra -I src/OpenNeXAS.Core/include \
//       tests/baldr_opacity.cpp src/OpenNeXAS.Core/src/engine/settings.cpp \
//       src/OpenNeXAS.Core/src/engine/profile.cpp src/OpenNeXAS.Core/src/formats/json.cpp \
//       src/OpenNeXAS.Core/src/formats/text.cpp src/OpenNeXAS.Core/src/formats/pac_archive.cpp \
//       src/OpenNeXAS.Core/src/formats/formats.cpp src/OpenNeXAS.Core/src/formats/script.cpp \
//       src/OpenNeXAS.Core/src/formats/compression.cpp -o build/opacity-check/baldr_opacity
// Run: build/opacity-check/baldr_opacity   (exit 0 = all checks pass)
//
// Only Settings' public API is used, in the same order as Game::open
// (load, then set_profile_defaults). All files go to a fresh temp directory.

#include "settings.h"
#include "profile.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>

namespace {
int checks = 0, failures = 0;
void expect(const char* name, double actual, double wanted) {
    ++checks;
    bool ok = std::fabs(actual - wanted) < 1e-9;
    if (!ok) ++failures;
    std::cout << (ok ? "PASS " : "FAIL ") << name << " opacity=" << actual << " want=" << wanted << "\n";
}

nexas::GameProfile profile(const char* id, nexas::Generation g) {
    nexas::GameProfile p;
    p.id = id;
    p.generation = g;
    return p;
}
nexas::GameProfile baldr() { return profile("BALDRSKYDIVE2", nexas::Generation::Majikoi); }
nexas::GameProfile majikoi() { return profile("MAJIKOI", nexas::Generation::Majikoi); }
nexas::GameProfile majikoi_s() { return profile("MAJIKOI_S", nexas::Generation::MajikoiS); }
nexas::GameProfile aozora() { return profile("AOZORA", nexas::Generation::Aozora); }

// Mirror Game::open: load the settings file, then apply the profile defaults.
void open_like(nexas::Settings& s, const std::string& path, const nexas::GameProfile& p) {
    s.load(path);
    s.set_profile_defaults(p);
}

void write_file(const std::filesystem::path& path, const char* json) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << json;
}
} // namespace

int main() {
    namespace fs = std::filesystem;
    // Unique fresh directory created atomically with create_directory retries
    // (fails rather than reusing an existing path); only this directory —
    // never a predictable shared path — is cleaned up below.
    std::error_code ec;
    fs::path dir;
    bool created = false;
    std::random_device rd;
    for (int attempt = 0; attempt < 100 && !created; ++attempt) {
        std::ostringstream suffix;
        suffix << std::hex << rd() << '-' << attempt;
        dir = fs::temp_directory_path() / ("nexas-baldr-opacity-" + suffix.str());
        ec.clear();
        created = fs::create_directory(dir, ec);
    }
    if (!created) { std::cerr << "cannot create temp directory\n"; return 2; }
    const std::string absent = (dir / "absent.json").string();
    const std::string explicit1 = (dir / "explicit1.json").string();
    const std::string explicit08 = (dir / "explicit08.json").string();
    const std::string legacy = (dir / "legacy.json").string();
    const std::string roundtrip = (dir / "roundtrip.json").string();
    write_file(explicit1, "{\"WindowOpacity\":1.0,\"Options\":{},\"Sliders\":{},\"Keys\":{}}");
    write_file(explicit08, "{\"WindowOpacity\":0.8,\"Options\":{},\"Sliders\":{},\"Keys\":{}}");
    write_file(legacy, "{\"TextSpeed\":20,\"Options\":{},\"Sliders\":{},\"Keys\":{}}");

    { // Fresh install (no settings file): Baldr defaults to 16/32.
        nexas::Settings s; open_like(s, absent, baldr()); expect("absent_baldr", s.window_opacity, 0.5);
    }
    { // Fresh install, other generations keep 1.0.
        nexas::Settings s; open_like(s, absent, majikoi()); expect("absent_majikoi", s.window_opacity, 1.0);
        nexas::Settings t; open_like(t, absent, majikoi_s()); expect("absent_majikoi_s", t.window_opacity, 1.0);
        nexas::Settings u; open_like(u, absent, aozora()); expect("absent_aozora", u.window_opacity, 1.0);
    }
    { // Explicit saved values are preserved, including 1.0.
        nexas::Settings s; open_like(s, explicit1, baldr()); expect("explicit_1.0_baldr", s.window_opacity, 1.0);
        nexas::Settings t; open_like(t, explicit08, baldr()); expect("explicit_0.8_baldr", t.window_opacity, 0.8);
        // ...also across a later profile switch without reloading the file.
        t.set_profile_defaults(majikoi()); expect("explicit_0.8_then_majikoi", t.window_opacity, 0.8);
    }
    { // Legacy file without the WindowOpacity key: profile default applies.
        nexas::Settings s; open_like(s, legacy, baldr()); expect("legacy_missing_key_baldr", s.window_opacity, 0.5);
        expect("legacy_other_fields_kept", s.text_speed, 20);
    }
    { // Load called after defaults were already set (legacy key absent):
      // the profile default must survive the load.
        nexas::Settings s; s.set_profile_defaults(baldr()); s.load(legacy);
        expect("load_after_defaults_legacy", s.window_opacity, 0.5);
    }
    { // Defaults first, then load(absent) / load(corrupt): load's early
      // returns must preserve the already-applied Baldr default.
        const std::string corrupt = (dir / "corrupt.json").string();
        write_file(corrupt, "{");
        nexas::Settings s; s.set_profile_defaults(baldr());
        expect("defaults_then_load_absent_pre", s.window_opacity, 0.5);
        s.load(absent); expect("defaults_then_load_absent", s.window_opacity, 0.5);
        s.load(corrupt); expect("defaults_then_load_corrupt", s.window_opacity, 0.5);
    }
    { // Reset restores the profile default.
        nexas::Settings s; open_like(s, absent, baldr()); s.window_opacity = 0.9;
        s.reset_to_defaults(); expect("reset_baldr", s.window_opacity, 0.5);
        nexas::Settings t; open_like(t, absent, majikoi()); t.window_opacity = 0.9;
        t.reset_to_defaults(); expect("reset_majikoi", t.window_opacity, 1.0);
    }
    { // Fresh Baldr default persists through save + reload.
        nexas::Settings s; open_like(s, absent, baldr());
        expect("roundtrip_save_ok", s.save(roundtrip) ? 1.0 : 0.0, 1.0);
        nexas::Settings t; open_like(t, roundtrip, baldr()); expect("roundtrip_baldr", t.window_opacity, 0.5);
    }
    // Baldr sound-page sliders with self-keyed Settings rows (742-744, 746, 747;
    // Steam raw 742-747 at sequence positions 5-7, 9, 10). Dive1 heads rows
    // 721-723, 725, 726 (kind 13, max 32) point at variables whose final store
    // in the defaults routine 0x58d7e0 is 32: [0x833e64] at 0x58dbd2,
    // [0x833e68] at 0x58dbd7, [0x833e6c] at 0x58dbdc, [0x833ce8] at 0x58d90e,
    // [0x833e70] at 0x58dbe1. So fresh and reset values are 32/32 = 1.0, like
    // the canonical volume sliders 152-156. Rows 748 and 751 have no Dive1
    // counterpart and stay at the generic 0.5 fallback for now.
    {
        const int rows[5] = {742, 743, 744, 746, 747};
        { // Fresh Baldr: full scale.
            nexas::Settings s; open_like(s, absent, baldr());
            for (int r : rows) expect("baldr_slider_fresh", s.slider(r), 1.0);
            expect("baldr_slider748_deferred", s.slider(748), 0.5);
            expect("baldr_slider751_deferred", s.slider(751), 0.5);
        }
        { // Reset restores full scale after a user change.
            nexas::Settings s; open_like(s, absent, baldr());
            for (int r : rows) s.sliders[r] = 0.25;
            s.reset_to_defaults();
            for (int r : rows) expect("baldr_slider_reset", s.slider(r), 1.0);
        }
        { // A saved user value overrides the profile default, in both load orders.
            const std::string saved = (dir / "sliders742.json").string();
            write_file(saved.c_str(), "{\"Options\":{},\"Sliders\":{\"742\":0.25,\"746\":0.75},\"Keys\":{}}");
            nexas::Settings s; open_like(s, saved, baldr());
            expect("baldr_slider_saved742", s.slider(742), 0.25);
            expect("baldr_slider_saved746", s.slider(746), 0.75);
            expect("baldr_slider_saved743_default", s.slider(743), 1.0);
            nexas::Settings t; t.set_profile_defaults(baldr()); t.load(saved);
            expect("baldr_slider_saved742_after_defaults", t.slider(742), 0.25);
            // Load of an absent file after defaults keeps the profile value.
            nexas::Settings u; u.set_profile_defaults(baldr()); u.load(absent);
            expect("baldr_slider_load_absent_after_defaults", u.slider(742), 1.0);
        }
        { // Other generations keep the generic 0.5 fallback for these rows.
            nexas::Settings s; open_like(s, absent, majikoi()); expect("majikoi_slider742", s.slider(742), 0.5);
            nexas::Settings t; open_like(t, absent, majikoi_s()); expect("majikoi_s_slider742", t.slider(742), 0.5);
            nexas::Settings u; open_like(u, absent, aozora()); expect("aozora_slider742", u.slider(742), 0.5);
        }
    }

    fs::remove_all(dir, ec);
    std::cout << checks - failures << "/" << checks << " checks passed\n";
    return failures ? 1 : 0;
}
