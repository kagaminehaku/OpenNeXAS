// What the engine makes of BALDR FORCE's archives while it runs (force.h).
#include "engine.h"
#include "force.h"
#include "engine/engine_internal.h"

namespace nexas {

// The first of its archives a file is in: Exe.pac, Update.pac, then those named, then any.
AssetRef Engine::find_force(const std::string& name, std::initializer_list<const char*> archives) const {
    if (name.rfind("visual|", 0) == 0) return {"@force", name};
    const std::string key = lower_ascii(name);
    auto in = [&](const std::string& archive) {
        const auto it = archives_.find(archive);
        return it != archives_.end() && (it->second.by_name.count(key) || it->second.loose_files.count(key));
    };
    for (const char* a : {"exe", "update"})
        if (in(a)) return {a, name};
    for (const char* a : archives)
        if (in(lower_ascii(a))) return {a, name};
    for (const auto& [archive, files] : archives_)
        if (in(archive)) return {archive, name};
    return {};
}

// The face of a line is also that of the speaker's picture (0x49bfc0).
void Engine::apply_force_face(const std::string& code, int fade_ms) {
    const std::string file = lower_ascii(force::speaker_file(scene_.speaker_char));
    if (file.empty() || !stand_) return;
    auto speaker_of = [&](int row) { // by the .ani: "mino1a2.ANI"
        return lower_ascii(stand_->get_str(row, 3)).rfind(file.substr(3, 4), 0) == 0;
    };
    for (auto& [slot, st] : scene_.stands) {
        if (st.row < 0 || st.row >= stand_->count() || !speaker_of(st.row) || stand_->get_str(st.row, 2) == code) continue;
        for (int row = 0; row < stand_->count(); ++row)
            if (stand_->get_str(row, 2) == code && speaker_of(row)) {
                st.row = row;
                st.fade_ms = fade_ms;
                break;
            }
    }
}

} // namespace nexas
