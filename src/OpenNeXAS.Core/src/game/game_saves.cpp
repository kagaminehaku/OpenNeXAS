#include "game/game_internal.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace nexas {

// --- Saves ---

bool Game::save_slot(int slot) {
    if (!can_save()) {
        status("Can only save while waiting for a click or a choice");
        return false;
    }
    const int mark = script_save_ ? engine_.scene().menu_arg : -1; // ScriptVm::call_builtin_baldr_2009, 0x002
    if (mark >= 0) engine_.vm().write_sys_var(mark, 1);
    bool ok = engine_.save_to(slot, waiting_ == WaitKind::Choice,
                              profile().generation == Generation::Aozora ? &choice_points_ : nullptr);
    if (mark >= 0) engine_.vm().write_sys_var(mark, 0);
    if (ok) {
        Json t = Json::object();
        t["Op"] = "thumbnail";
        t["Path"] = thumbnail_path(slot);
        request(t);
        if (!profile().is_majikoi_family() && slot > 0) {
            play_system_se(5); // Parfait 0x411c90:858 / Aozora: SystemSE_Save
            info(program_text("%d番にセーブしました", slot));
            if (profile().generation == Generation::Aozora && slot <= 99) {
                settings_.options[0x10918] = slot - 1; // Aozora DAT_00a86918 (0x410f90:903): last manual save slot
                save_settings();
            }
        }
    }
    status(ok ? (slot == 0 ? "Quick saved" : "Saved to slot " + std::to_string(slot)) : "Save failed");
    return ok;
}

// An autosave (0x4540f0): the autosaves move one row down (files 100-118 to 101-119, the last
// one dropped: DeleteFileA / MoveFileA from slot 118 down to 100), the state is written to the
// first (0x450a80 with 99, the exe's slots being one less than its file numbers) and the info line
// says オートセーブしました.
void Game::edit_text(double x, double y, double w, double h, const std::string& text, int max_bytes,
                     std::function<void(bool, const std::string&)> done) {
    edit_done_ = std::move(done);
    Json j = Json::object();
    j["Op"] = "edit";
    j["X"] = x, j["Y"] = y, j["W"] = w, j["H"] = h;
    j["Text"] = text;
    j["MaxBytes"] = max_bytes;
    request(j);
}

uint32_t Game::char_font_colour(int char_id, uint32_t fallback) const {
    if (char_id < 0) return fallback;
    if (!font_colors_loaded_) {
        font_colors_ = engine_.font_colors();
        font_colors_loaded_ = true;
    }
    auto it = char_color_groups_.find(char_id);
    int group = it != char_color_groups_.end() ? it->second : (char_color_groups_[char_id] = engine_.char_color_group(char_id));
    if (group < 0 || group >= static_cast<int>(font_colors_.size())) return fallback;
    int base = 200 + 4 * group;
    auto ch = [&](int k, int def) {
        auto s = settings_.sliders.find(base + k);
        if (profile().is_fossette() && group >= GameProfile::FossetteColourGroups) s = settings_.sliders.end(); // no rows for them
        int v = s != settings_.sliders.end() ? static_cast<int>(std::lround(s->second * 16)) : def;
        return static_cast<uint32_t>(std::clamp(v * 16, 0, 255));
    };
    const auto& fc = font_colors_[group];
    uint32_t rgb = ch(0, fc.r) << 16 | ch(1, fc.g) << 8 | ch(2, fc.b);
    return rgb == 0 ? 1 : rgb; // 0x408cd0: an all-zero colour gets blue 1

}

// 0x467dbd: [0x632990] (row 137: 文字のグラデーション, 0 none, 1 weak, 2 medium default, 3 strong)
// shifts each channel of the character's FontColor by (top_delta, bottom_delta): table
// {0,0, 0,-0x80, 0x40,-0x40, 0x80,0}; the top is capped at 255, the bottom floored at 0.
void Game::apply_text_gradient(TextStyle& s, uint32_t rgb) const {
    int mode = std::clamp(settings_.option(137), 0, 3);
    static const int top_d[4] = {0, 0, 0x40, 0x80};
    static const int bot_d[4] = {0, -0x80, -0x40, 0};
    auto shift = [&](int d) {
        int r = std::clamp(static_cast<int>((rgb >> 16) & 0xff) + d, 0, 255);
        int g = std::clamp(static_cast<int>((rgb >> 8) & 0xff) + d, 0, 255);
        int b = std::clamp(static_cast<int>(rgb & 0xff) + d, 0, 255);
        return 0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(b);
    };
    s.top = shift(top_d[mode]);
    s.bottom = shift(bot_d[mode]);
    s.gradient = mode != 0;
}

void Game::cycle_font(int d) {
    if (fonts_.empty()) return;
    std::string now = settings_.font.empty() ? profile().ui_text(13, "ＭＳ ゴシック") : settings_.font;
    auto at = std::find(fonts_.begin(), fonts_.end(), now);
    int n = static_cast<int>(fonts_.size());
    int i = at == fonts_.end() ? 0 : static_cast<int>((at - fonts_.begin() + d + n) % n);
    settings_.font = fonts_[i];
    Json f = Json::object();
    f["Op"] = "font";
    f["Name"] = settings_.font;
    request(f);
}

bool Game::save_rotating(int first, int last) {
    namespace fs = std::filesystem;
    std::error_code ec;
    for (int s = last - 1; s >= first; --s) {
        engine_.delete_save(s + 1);
        engine_.swap_saves(s, s + 1);
        fs::remove(fs::u8path(thumbnail_path(s + 1)), ec);
        if (fs::exists(fs::u8path(thumbnail_path(s)), ec)) fs::rename(fs::u8path(thumbnail_path(s)), fs::u8path(thumbnail_path(s + 1)), ec);
    }
    if (!engine_.save_to(first, waiting_ == WaitKind::Choice)) return false;
    Json t = Json::object();
    t["Op"] = "thumbnail";
    t["Path"] = thumbnail_path(first);
    request(t);
    return true;
}

void Game::autosave() {
    // Parfait (0x41e9d0) & Aozora (0x423190) keep 10 autosaves, files 100-109 (9 moves); Majikoi keeps 20.
    if (save_rotating(profile().rules.first_autosave_slot, profile().rules.last_autosave_slot))
        info(program_text("オートセーブしました"));
}

// The save list's move and delete: the save and its thumbnail together.
void Game::swap_slots(int a, int b) {
    engine_.swap_saves(a, b);
    std::error_code ec;
    namespace fs = std::filesystem;
    fs::path ta = fs::u8path(thumbnail_path(a)), tb = fs::u8path(thumbnail_path(b)), tmp = fs::u8path(thumbnail_path(a) + ".swap");
    bool has_a = fs::exists(ta, ec), has_b = fs::exists(tb, ec);
    if (has_a) fs::rename(ta, tmp, ec);
    if (has_b) fs::rename(tb, ta, ec);
    if (has_a) fs::rename(tmp, tb, ec);
}

void Game::delete_slot(int slot) {
    engine_.delete_save(slot);
    std::error_code ec;
    std::filesystem::remove(std::filesystem::u8path(thumbnail_path(slot)), ec);
}

bool Game::load_slot(int slot) {
    if (!engine_.is_open()) return false;
    if (!gear_for_.empty()) {
        const std::string script = std::exchange(gear_for_, std::string());
        if (engine_.load_gear(slot)) return start_script(script, 0);
        status("Slot " + std::to_string(slot) + " is empty or unreadable");
        return_to_title();
        return false;
    }
    if (!engine_.load_from(slot, profile().generation == Generation::Aozora ? &choice_points_ : nullptr)) {
        status(slot == 0 ? "No quick save" : "Slot " + std::to_string(slot) + " is empty or unreadable");
        return false;
    }
    show_restored(!engine_.scene().choices.empty());
    if (!profile().is_majikoi_family() && slot > 0) {
        info(slot >= 100 ? program_text("AUTO %d番をロードしました", slot - 99)
                         : program_text("%d番をロードしました", slot));
    }
    status(slot == 0 ? "Quick loaded" : "Loaded slot " + std::to_string(slot));
    return true;
}

// Redraws everything after the engine state was replaced (load, previous choice).
void Game::show_restored(bool at_choice) {
    timer_at_ = -1;
    typing_ = false;
    backlog_open_ = false;
    backlog_shown_ = false;
    backlog_.clear();
    backdrop_ = 0;
    system_bar_ = false;
    window_hidden_ = false;
    stand_views_.clear();
    layer_views_.clear();
    dying_layers_.clear();
    dying_stands_.clear();
    ghosts_.clear();
    emitters_.clear();
    trail_frame_.clear();
    transition_.reset();
    hovered_button_ = -1;
    screen_.reset();
    closing_screens_.clear();
    typed_serial_ = -1;
    // 0x452068: a load starts the saved shake again, endless at its saved amplitude (0 for a shake
    // that was dying away, which then shows nothing).
    exe_shake_ = ExeShake{};
    ao_shake_ = AozoraShake{};
    {
        const SceneState& sc = engine_.scene();
        if (sc.shake_flags != 0) {
            if (!profile().is_majikoi_family()) {
                if (sc.shake_amp > 0) ao_shake_ = AozoraShake{sc.shake_amp, 0, 0, sc.shake_flags}; // Aozora 0x423570:8657
            } else {
                start_exe_shake(sc.shake_flags, 0, sc.shake_amp, sc.shake_period);
            }
        }
    }
    if (engine_.scene().in_select_map && !engine_.scene().parfait_map_slots.empty()) {
        waiting_ = WaitKind::SystemMenu;
        present();
        screen_ = make_parfait_select_map_screen(*this, engine_.scene().choices, engine_.scene().menu_arg != 0,
                                                 [this](int val) { continue_vm(val); });
        return;
    }
    script_save_ = false;
    if (engine_.vm().stopped_at(profile().is_force() ? 0x19 : profile().baldr_2009 ? 0x002 : -1)) { // saved from the script's own save menu: go on after it
        waiting_ = WaitKind::SystemMenu;
        present();
        continue_vm();
        return;
    }
    if (profile().is_force() && engine_.vm().stopped_at(0x0c)) { // before a fight
        waiting_ = WaitKind::SystemMenu;
        present();
        open_system_menu(0x0c);
        return;
    }
    waiting_ = at_choice ? WaitKind::Choice : WaitKind::Click;
    present();
    if (at_choice) show_choices();
    else if (!typing_) on_typing_done();
}

void Game::go_to_previous_choice() {
    if (choice_points_.empty()) return;
    if (waiting_ == WaitKind::Choice && choice_points_.size() > 1) choice_points_.pop_back();
    Json target = choice_points_.back();
    if (engine_.restore(target)) show_restored(target["AtChoice"].as_bool());
}

void Game::play_voice(const std::string& voice, int char_id) {
    Json ref = engine_.voice_file(voice);
    if (ref.is_null()) return;
    Json j = ref;
    // Replay voice-switch rule per generation:
    // - Majikoi (まじこい.exe 0x46c3b0, called by Control Bar replay 0x42963b and CBackLog 0x466198):
    //   checks [0x64b4d4 + 4*sw] == 0 at 0x46c46a and mutes replay too.
    // - Majikoi S (0x500d40, called by 0x527172 and CBackLogVoice 0x50528f), Majikoi A-1
    //   (0x4e3820, called by 0x459f68 and CBackLogVoice 0x4dc9da), Aozora (0x42fe60), and
    //   Parfait (0x404e90; 0x427393 is inline @v only) do not check the voice switch on replay.
    if (profile().generation == Generation::Majikoi) {
        int sw = engine_.char_voice_switch(char_id);
        if (sw >= 0) j["VoiceSwitch"] = sw;
    }
    j["Op"] = "play";
    j["Channel"] = "voice";
    double scale = (profile().generation == Generation::Parfait && voice == last_voice_)
        ? (std::clamp(last_voice_volume_, 0, 100) / 100.0) : 1.0;
    j["Volume"] = static_cast<double>(settings_.voice_volume) * scale;
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

void Game::play_volume_test(const std::string& channel, const std::string& name, double volume) {
    if (audio_.is_playing(channel) && channel == "bgm" && name == volume_test_bgm_) {
        audio_.stop(channel, 0);
        return;
    }
    const AssetRef ref = name.empty() ? AssetRef{} : engine_.find(name + ".ogg", {"Bgm", "Se", "Voice", "System"});
    if (!ref.valid()) return;
    if (channel == "bgm") volume_test_bgm_ = name;
    Json j = Json::object();
    j["Op"] = "play";
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    j["Channel"] = channel;
    j["Volume"] = volume;
    j["Loop"] = channel == "bgm";
    j["FadeMs"] = 0;
    request(j);
}

void Game::play_system_voice(int event_id) {
    if (!engine_.is_open() || fast()) return;
    int ch = -1;
    float vol = 1.0f;
    if (profile().generation == Generation::Aozora) {
        auto it = settings_.options.find(0x10000 + 0x978);
        ch = it != settings_.options.end() ? it->second : -1;
        auto vit = settings_.options.find(0x10000 + 0x908);
        vol = std::clamp(vit != settings_.options.end() ? vit->second : 0x40, 0, 0x40) / 64.0f;
    } else if (profile().generation == Generation::Parfait) {
        auto it = settings_.options.find(0x40000 + 0xaf3c);
        ch = it != settings_.options.end() ? it->second : 0;
        auto vit = settings_.options.find(0x40000 + 0xaed0);
        vol = std::clamp(vit != settings_.options.end() ? vit->second : 0x40, 0, 0x40) / 64.0f;
    } else {
        return;
    }
    if (ch < 1) return;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "SystemVoice%02d%02d", ch, event_id + 1);
    AssetRef ref = engine_.find(std::string(buf) + ".ogg", {"System"});
    if (!ref.valid()) ref = engine_.find(std::string(buf) + ".wav", {"System"});
    if (!ref.valid()) {
        for (const char* a : {"Update", "Update2", "Update3", "Update4", "Update5", "Voice", "Voice2", "Voice3", "Voice4"}) {
            ref = engine_.find(std::string(buf) + ".ogg", {a});
            if (ref.valid()) break;
            ref = engine_.find(std::string(buf) + ".wav", {a});
            if (ref.valid()) break;
        }
    }
    if (!ref.valid()) return;
    Json j = Json::object();
    j["Op"] = "play";
    j["Channel"] = "sysvoice";
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    j["Volume"] = static_cast<double>(vol);
    j["Loop"] = false;
    j["FadeMs"] = 0;
    request(j);
}

} // namespace nexas
