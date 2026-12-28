// What the engine makes of Platinum's archives while it runs: the rows of its files, letters and windows (platinum.h).
#include "engine.h"
#include "platinum.h"

#include <cstdlib>

namespace nexas {

std::vector<std::string> Engine::archive_files(const std::string& archive) const {
    std::vector<std::string> names;
    if (const auto it = archives_.find(archive); it != archives_.end()) {
        for (const auto& [name, entry] : it->second.by_name) names.push_back(name);
        for (const auto& [name, path] : it->second.loose_files) names.push_back(name);
    }
    return names;
}

// "text|font|colour|decoration|gradation|text" or "window|shape|frame|width|height|colour|alpha".
std::optional<std::vector<uint8_t>> Engine::platinum_picture(const std::string& name) const {
    std::vector<std::string> part;
    const size_t parts = name.rfind("text|", 0) == 0 ? 6 : 7;
    for (size_t at = 0; at <= name.size();) {
        const size_t end = part.size() + 1 == parts ? std::string::npos : name.find('|', at);
        part.push_back(name.substr(at, end == std::string::npos ? end : end - at));
        if (end == std::string::npos) break;
        at = end + 1;
    }
    if (part.size() != parts) return std::nullopt;
    auto number = [&](size_t i, int base = 10) { return static_cast<int>(std::strtoul(part[i].c_str(), nullptr, base)); };
    std::vector<uint8_t> png;
    if (parts == 6) {
        const auto [it, added] = platinum_fonts_.try_emplace(part[1]);
        if (added)
            if (auto data = read_file("Font", part[1])) it->second = PlatinumFont::parse(std::move(*data));
        if (it->second) png = it->second->draw(part[5], static_cast<uint32_t>(number(2, 16)), number(3), number(4));
    } else if (const auto chips = read_file("System", "WindowChip.bmp")) {
        png = platinum_window(*chips, number(1), number(2), number(3), number(4), static_cast<uint32_t>(number(5, 16)), number(6));
    }
    return png.empty() ? std::nullopt : std::make_optional(std::move(png));
}

// The rows of Visual.dat and Stand.dat a file has: the scripts of this game name files.
void Engine::name_platinum_rows() {
    auto rows = [](const std::unique_ptr<DatTable>& table, int column) {
        std::map<std::string, int> of;
        for (int row = 0; table && row < table->count(); ++row) of.emplace(table->get_str(row, column), row);
        return [of](const std::string& file) {
            std::string low = file;
            for (char& c : low)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
            const auto it = of.find(low);
            return it == of.end() ? -1 : it->second;
        };
    };
    vm_->picture_row = rows(visual_, 8);
    vm_->stand_row = rows(stand_, 3);
}

} // namespace nexas
