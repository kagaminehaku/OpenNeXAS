#include "engine/engine_internal.h"

namespace nexas {

// --- Audio ---

static const char* kVoiceArchives[] = {"Update5", "Update4", "Update3", "Update2", "Update",
                                       "Voice", "Voice2", "Voice3", "Voice4"};

AssetRef Engine::audio_file(const AudioRequest& request) const {
    auto find_audio = [&](const std::string& base, std::initializer_list<const char*> archives) -> AssetRef {
        if (base.empty()) return {};
        if (AssetRef ref = find(base + ".ogg", archives); ref.valid()) return ref;
        if (AssetRef ref = find(base + ".wav", archives); ref.valid()) return ref;
        return find(base, archives); // in case BGM table already includes extension (e.g. Parfait .wav)
    };
    auto find_baldr_se = [&](const std::string& name) -> AssetRef {
        if (name.empty()) return {};
        // Baldr Sky Dive1 CSe ctor 0x5fc600 passes the name
        // through 0x6ab6a0 to replace any extension with "ogg" (0x7046f0) and, if 0x44e480 yields
        // no CWave at 0x5fc84f, retries with "wav" (0x7046f4) at 0x5fc887.  0x6ab6a0's scan at
        // 0x6ab6d8 finds '.', truncates there, then 0x6ab5a0 appends the new extension.
        std::string stem = name;
        size_t slash = stem.find_last_of("/\\");
        size_t dot = stem.find_last_of('.');
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash)) stem.resize(dot);
        // 0x44e480 -> 0x6baec0 loads through the global CPack object [0x9b7b64] -> 0x6b7cc0 ->
        // CPack lookup 0x6b9280, so the filename is looked up across every mounted .pac (not only
        // Se.pac; Baldr Sky's System/Voice archives hold SEs the scripts call by name).
        auto any_archive = [&](const std::string& file) -> AssetRef {
            if (AssetRef ref = find(file, {"Se"}); ref.valid()) return ref;
            std::string key = lower_ascii(file);
            for (const auto& [archive, arc] : archives_)
                if (arc.by_name.count(key) || arc.loose_files.count(key)) return {archive, file};
            return {};
        };
        if (AssetRef ref = any_archive(stem + ".ogg"); ref.valid()) return ref;
        if (AssetRef ref = any_archive(stem + ".wav"); ref.valid()) return ref;
        return {};
    };
    switch (request.kind) {
    case AudioKind::Bgm:
    case AudioKind::Bgm2: {
        int r = bgm_table_row(request.channel);
        if (r < 0) return {};
        return find_audio(bgm_->get_str(r, 0), {"Bgm"});
    }
    case AudioKind::Se:
        if (!request.has_name) return {};
        if (profile_.is_baldr_sky()) return find_baldr_se(request.name);
        return find_audio(request.name, {"Se"});
    case AudioKind::Voice:
        if (!request.has_name || request.name.empty()) return {};
        if (!profile_.voice_archives.empty()) {
            for (const std::string& a : profile_.voice_archives)
                if (AssetRef ref = find_audio(request.name, {a.c_str()}); ref.valid()) return ref;
            return {};
        }
        for (const char* a : kVoiceArchives)
            if (AssetRef ref = find_audio(request.name, {a}); ref.valid()) return ref;
        return {};
    case AudioKind::SystemVoice: // .ogg, else .wav (exe 0x4095d0 / 0x405010 / 0x4085f0)
        if (AssetRef ref = find_audio(request.name, {"System"}); ref.valid()) return ref;
        if (!profile_.voice_archives.empty()) {
            for (const std::string& a : profile_.voice_archives)
                if (AssetRef ref = find_audio(request.name, {a.c_str()}); ref.valid()) return ref;
            return {};
        }
        for (const char* a : kVoiceArchives)
            if (AssetRef ref = find_audio(request.name, {a}); ref.valid()) return ref;
        return {};
    case AudioKind::BgmVolume:
    case AudioKind::Bgm2Volume:
    case AudioKind::SeVolume:
    case AudioKind::BgmPause:
    case AudioKind::BgmResume:
        return {};
    }
    return {};
}

Json Engine::voice_file(const std::string& voice) const {
    AudioRequest r;
    r.kind = AudioKind::Voice;
    r.has_name = true;
    r.name = voice;
    return asset_json(audio_file(r));
}

int Engine::char_voice_switch(int char_id) {
    // Majikoi (0x46a328 / 0x46c3b0), Majikoi S (0x5013f2), Majikoi A-1 (0x4e5cdc) & Aozora (0x4308bd):
    // Char.dat col 2 names the voice switch index (-1 when unattributed).
    // Parfait (0x427080:764 / 0x427393): (&DAT_00e9a63c)[char_id] where char_id 1..10 map to sw 0..9.
    if (profile_.generation == Generation::Parfait)
        return (char_id >= 1 && char_id <= 10) ? char_id - 1 : -1;
    if (!voice_switches_built_) {
        voice_switches_built_ = true;
        if (auto chars = load_table("Char.dat"); chars && chars->columns() >= 3 && !chars->is_string(2))
            for (int c = 0; c < chars->count(); ++c) char_voice_switch_.push_back(chars->get_int(c, 2));
    }
    return (char_id >= 0 && char_id < static_cast<int>(char_voice_switch_.size())) ? char_voice_switch_[char_id] : -1;
}

void Engine::play_bgm(int row) {
    scene_.pending_audio.push_back({AudioKind::Bgm, row, true, "", 100, false, 0});
}

std::string Engine::bgm_title(int row) const {
    int r = bgm_table_row(row);
    if (r < 0 || !bgm_ || !bgm_->is_string(1)) return "";
    return bgm_->get_str(r, 1);
}

float Engine::set_volumes(float bgm, float se, float voice) {
    bgm_volume_ = bgm;
    se_volume_ = se;
    voice_volume_ = voice;
    return bgm_request_volume_ * bgm_volume_ * bgm_track_factor_;
}

std::vector<std::pair<std::string, float>> Engine::active_channel_volumes() const {
    std::vector<std::pair<std::string, float>> out;
    out.emplace_back("bgm", bgm_request_volume_ * bgm_volume_ * bgm_track_factor_);
    out.emplace_back("bgm2", bgm2_request_volume_ * bgm_volume_ * bgm2_track_factor_);
    out.emplace_back("voice", voice_request_volume_ * voice_volume_);
    for (const auto& [ch, req] : se_request_volumes_)
        out.emplace_back(ch, req * se_volume_);
    return out;
}

int Engine::bgm_table_row(int row) const {
    if (!bgm_ || row < 0) return -1;
    int r = row;
    if (profile_.generation == Generation::Parfait && bgm_bank_offset_ > 0 && row < 39 &&
        row + bgm_bank_offset_ < bgm_->count())
        r = row + bgm_bank_offset_;
    return r < bgm_->count() ? r : -1;
}

// Majikoi 0x41ce60, Aozora 0x402540, Parfait 0x4055e0: all three multiply BGM amplitude by
// Bgm.dat column 3 / 100.
float Engine::bgm_track_factor(int row) const {
    int r = bgm_table_row(row);
    if (r < 0 || !bgm_ || bgm_->columns() < 4 || bgm_->is_string(3))
        return 1;
    return std::max(0, bgm_->get_int(r, 3)) / 100.0f;
}

// Turns the scene's queued audio requests into mixer commands. While skipping, voices and
// one-shot sound effects are dropped; BGM changes still apply.
void Engine::reset_audio() {
    stop_all_audio_ = false;
    bgm_row_ = -1;
    bgm2_row_ = -1;
    se_channels_.clear();
    se_request_volumes_.clear();
    voice_request_volume_ = 1;
}

Json Engine::process_audio(bool skipping, bool bgm_playing) {
    Json out = Json::array();
    auto stop = [&](const std::string& channel, int fade) {
        Json j = Json::object();
        j["Op"] = "stop";
        j["Channel"] = channel;
        j["FadeMs"] = fade;
        out.push_back(j);
    };
    auto play = [&](const std::string& channel, const AssetRef& ref, double volume, bool loop, int fade, int bgm_row = -1,
                    int pitch = 100, int voice_switch = -1, bool if_idle = false, int loop_start = 0, int start_sample = 0,
                    double start_volume = -1.0) {
        Json j = asset_json(ref);
        if (if_idle) j["IfIdle"] = true;
        if (pitch != 100) j["Pitch"] = pitch;
        if (voice_switch >= 0) j["VoiceSwitch"] = voice_switch;
        if (loop_start > 0) j["LoopStart"] = loop_start;
        if (start_sample > 0) j["StartSample"] = start_sample;
        if (start_volume >= 0.0) j["StartVolume"] = start_volume;
        j["Op"] = "play";
        j["Channel"] = channel;
        j["Volume"] = volume;
        j["Loop"] = loop;
        j["FadeMs"] = fade;
        if (bgm_row >= 0) j["BgmRow"] = bgm_row;
        out.push_back(j);
    };
    auto bgm_loop_info = [&](int row, bool& loops, int& loop_start) {
        int r = bgm_table_row(row);
        int lp = (r >= 0 && bgm_ && bgm_->columns() >= 3 && !bgm_->is_string(2)) ? bgm_->get_int(r, 2) : 0;
        if (profile_.is_majikoi_family()) {
            loops = true;
            loop_start = std::max(0, lp);
        } else {
            // Aozora Bgm.dat +0x60 (0x4026b2) & Parfait BGMInfo.dat +0x80 (0x405387): <0 = one-shot, >=0 = loop sample.
            loops = (lp >= 0);
            loop_start = std::max(0, lp);
        }
    };
    if (stop_all_audio_) {
        Json j = Json::object();
        j["Op"] = "stopall";
        out.push_back(j);
        stop_all_audio_ = false;
        bgm_playing = false;
    }

    for (const auto& request : scene_.pending_audio) {
        double volume = std::clamp(request.volume, 0, 100) / 100.0;
        switch (request.kind) {
        case AudioKind::Bgm:
            if (request.restart) {
                if (bgm_row_ < 0) break;
                AudioRequest again = request;
                again.channel = bgm_row_;
                again.has_name = true;
                AssetRef ref = audio_file(again);
                if (ref.valid()) {
                    bool loops = true;
                    int loop_start = 0;
                    bgm_loop_info(bgm_row_, loops, loop_start);
                    play("bgm", ref, bgm_request_volume_ * bgm_volume_ * bgm_track_factor_, loops, 0, bgm_row_, 100, -1, false, loop_start, 0);
                    bgm_playing = true;
                }
            } else if (!request.has_name) {
                stop("bgm", request.fade_ms);
                bgm_row_ = -1;
                bgm_playing = false;
            } else if (request.channel != bgm_row_ || !bgm_playing) {
                int row = request.channel;
                bool loops = true;
                int loop_start = 0;
                bgm_loop_info(row, loops, loop_start);
                bgm_request_volume_ = static_cast<float>(volume);
                bgm_track_factor_ = bgm_track_factor(row);
                AssetRef ref = audio_file(request);
                if (ref.valid()) {
                    int start_smp = (request.skip_intro && loop_start > 0) ? loop_start : 0;
                    double start_vol = (request.fade_ms > 0 && request.start_volume > 0)
                        ? (std::clamp(request.start_volume, 0, 100) / 100.0) * bgm_volume_ * bgm_track_factor_ : -1.0;
                    play("bgm", ref, volume * bgm_volume_ * bgm_track_factor_, loops, request.fade_ms, row, 100, -1, false,
                         loop_start, start_smp, start_vol);
                    // Aozora 0x41eaf0 / Parfait 0x41b980:1434: one-shot tracks do not stay in bgm_row_ (neither saved nor blocking replay).
                    bgm_row_ = loops ? row : -1;
                    bgm_playing = true;
                } else {
                    bgm_row_ = loops ? row : -1;
                }
            }
            break;
        case AudioKind::Se: {
            if (!request.has_name) {
                if (request.channel >= 0) {
                    std::string ch = "se" + std::to_string(request.channel);
                    stop(ch, request.fade_ms);
                    se_request_volumes_.erase(ch);
                } else if (request.auto_only) { // the sounds without a channel (exe 0x44ad80, Parfait 0x065)
                    for (int k = 0; k < 8; ++k) {
                        std::string ch = "se-auto" + std::to_string(k);
                        stop(ch, request.fade_ms);
                        se_request_volumes_.erase(ch);
                    }
                } else { // -1: every channel (exe 0x44ac80)
                    for (const auto& name : se_channels_) stop(name, request.fade_ms);
                    se_channels_.clear();
                    se_request_volumes_.clear();
                }
                break;
            }
            if (skipping && !request.loop) break;
            std::string channel = request.channel >= 0 ? "se" + std::to_string(request.channel)
                                                       : "se-auto" + std::to_string(auto_se_channel_++ % 8);
            AudioRequest wanted = request;
            if (request.voice_char >= 0) wanted.kind = AudioKind::Voice; // a voice that loops (BALDR SKY 0x195)
            AssetRef ref = audio_file(wanted);
            if (ref.valid()) {
                double start_vol = (request.fade_ms > 0 && request.start_volume > 0)
                    ? (std::clamp(request.start_volume, 0, 100) / 100.0) * se_volume_ : -1.0;
                play(channel, ref, volume * (request.voice_char >= 0 ? voice_volume_ : se_volume_), request.loop, request.fade_ms, -1,
                     request.pitch, request.voice_char >= 0 ? char_voice_switch(request.voice_char) : -1,
                     request.if_idle, 0, 0, start_vol);
                se_channels_.insert(channel);
                se_request_volumes_[channel] = static_cast<float>(volume);
            }
            break;
        }
        case AudioKind::SystemVoice: { // one channel (exe object 0x640910 / Aozora 0x405010 / Parfait 0x4085f0)
            if (skipping) { stop("sysvoice", 0); break; }
            AudioRequest req = request;
            if (!req.has_name || req.name.empty()) {
                // Aozora 0x01e (CChar_00405010) & Parfait 0x01b (CConfig_PlaySystemVoice_004085f0):
                // SystemVoice<char%02d><id+1%02d>.ogg when character >= 1.
                if (sysvoice_char_ < 1) break;
                char buf[32];
                std::snprintf(buf, sizeof(buf), "SystemVoice%02d%02d", sysvoice_char_, req.channel + 1);
                req.name = buf;
                req.has_name = true;
            }
            AssetRef ref = audio_file(req);
            float vol = profile_.is_majikoi_family() ? 1.0f : sysvoice_volume_;
            if (ref.valid()) play("sysvoice", ref, vol, false, 0);
            else fprintf(stderr, "[audio] %s not found\n", req.name.c_str());
            break;
        }
        case AudioKind::SystemSe: { // Aozora 0x01d (CMain_0041b220 -> CChar_00405000)
            if (skipping) break;
            Json j = Json::object();
            j["Op"] = "sysse";
            j["Id"] = request.channel;
            out.push_back(j);
            break;
        }
        case AudioKind::BgmVolume: {
            bgm_request_volume_ = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = "bgm";
            j["Volume"] = volume * bgm_volume_ * bgm_track_factor_;
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::Bgm2:
            if (request.restart) {
                if (bgm2_row_ < 0) break;
                AudioRequest again = request;
                again.channel = bgm2_row_;
                again.has_name = true;
                AssetRef ref = audio_file(again);
                if (ref.valid()) {
                    bool loops = true;
                    int loop_start = 0;
                    bgm_loop_info(bgm2_row_, loops, loop_start);
                    play("bgm2", ref, bgm2_request_volume_ * bgm_volume_ * bgm2_track_factor_, loops, 0, -1, 100, -1, false, loop_start, 0);
                }
            } else if (!request.has_name) {
                stop("bgm2", request.fade_ms);
                bgm2_row_ = -1;
            } else if (request.channel != bgm2_row_) {
                int row = request.channel;
                bool loops = true;
                int loop_start = 0;
                bgm_loop_info(row, loops, loop_start);
                bgm2_request_volume_ = static_cast<float>(volume);
                bgm2_track_factor_ = bgm_track_factor(row);
                AssetRef ref = audio_file(request);
                if (ref.valid()) {
                    int start_smp = (request.skip_intro && loop_start > 0) ? loop_start : 0;
                    double start_vol = (request.fade_ms > 0 && request.start_volume > 0)
                        ? (std::clamp(request.start_volume, 0, 100) / 100.0) * bgm_volume_ * bgm2_track_factor_ : -1.0;
                    play("bgm2", ref, volume * bgm_volume_ * bgm2_track_factor_, loops, request.fade_ms, -1, 100, -1, false,
                         loop_start, start_smp, start_vol);
                }
                bgm2_row_ = loops ? row : -1;
            }
            break;
        case AudioKind::Bgm2Volume: {
            bgm2_request_volume_ = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = "bgm2";
            j["Volume"] = volume * bgm_volume_ * bgm2_track_factor_;
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::SeVolume: {
            std::string ch = "se" + std::to_string(request.channel);
            se_request_volumes_[ch] = static_cast<float>(volume);
            Json j = Json::object();
            j["Op"] = "setvolume";
            j["Channel"] = ch;
            j["Volume"] = volume * (request.voice_char >= 0 ? voice_volume_ : se_volume_);
            j["FadeMs"] = request.fade_ms;
            out.push_back(j);
            break;
        }
        case AudioKind::BgmPause:
        case AudioKind::BgmResume: {
            Json j = Json::object();
            j["Op"] = (request.kind == AudioKind::BgmPause) ? "pause" : "resume";
            j["Channel"] = request.channel == 1 ? "bgm2" : "bgm";
            out.push_back(j);
            break;
        }
        case AudioKind::Voice: {
            if (!request.has_name || request.name.empty() || skipping) { stop("voice", request.fade_ms); break; }
            AssetRef ref = audio_file(request);
            int sw = char_voice_switch(request.voice_char);
            if (ref.valid()) {
                voice_request_volume_ = static_cast<float>(volume);
                play("voice", ref, volume * voice_volume_, false, 0, -1, 100, sw);
            }
            else fprintf(stderr, "[audio] voice %s.ogg not found\n", request.name.c_str());
            break;
        }
        }
    }
    scene_.pending_audio.clear();
    return out;
}

} // namespace nexas
