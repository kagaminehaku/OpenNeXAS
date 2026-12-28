#include "baldr_battle.h"
#include "engine.h"
#include "game.h"
#include "opcodes.h"

#include <algorithm>
#include <cmath>

namespace nexas {

void Engine::make_battle() {
    battle_.reset();
    if (!profile_.is_baldr_dive1()) return;
    BaldrBattle::Files files;
    files.read = [this](const std::string& name) -> std::optional<std::vector<uint8_t>> {
        const AssetRef ref = find_anywhere(name);
        return ref.valid() ? read_file(ref.archive, ref.file) : std::nullopt;
    };
    files.sprite = [this](const std::string& name) { return load_spm(name); };
    battle_ = std::make_unique<BaldrBattle>(std::move(files));
    vm_->battle_command = [this](uint32_t id, const std::vector<int>& args) -> std::optional<int> {
        int x = 0, y = 0;
        switch (id) {
        case builtin::ScreenScroll: battle_->leave_camera(); return std::nullopt; // the script's own way
        case 0x1d6: case 0x1d7: // 0x415ee0, 0x415f00: how far the screen is scrolled
            if (!battle_->camera(x, y)) x = static_cast<int>(-scene_.screen.dx), y = static_cast<int>(-scene_.screen.dy);
            return id == 0x1d6 ? x : y;
        case 0x1f5: battle_->see_from(static_cast<int>(-scene_.screen.dx), static_cast<int>(-scene_.screen.dy)); break;
        default: break;
        }
        return battle_->command(id, args);
    };
    vm_->battle_acts = [this] {
        if (!battle_->live) battle_->finish_acting();
        return battle_->acting();
    };
}

void Game::step_battle() {
    BaldrBattle* battle = engine_.battle();
    if (!battle) return;
    battle->live = !fast();
    if (!battle->shown() || engine_.scene().sprites_paused || screen_ || backlog_open_ || confirm_) return;
    battle->step();
    for (auto& s : battle->sounds)
        if (battle->live && (!s.name.empty() || s.channel >= 0))
            engine_.scene().pending_audio.push_back({AudioKind::Se, s.channel, !s.name.empty(), s.name, 100, s.channel >= 0, 0});
    battle->sounds.clear();
    int x = 0, y = 0;
    if (!battle->camera(x, y)) return;
    auto& screen = engine_.scene().screen;
    screen.dx = -x, screen.dy = -y;
    screen.scroll_ms = 0;
    view_.dx.set(-x), view_.dy.set(-y);
}

// The arena in its own places; draw_world moves it by the scroll and zooms it.
void Game::draw_battle(DrawList& list) {
    const BaldrBattle* battle = engine_.battle();
    if (!battle || !battle->shown()) return;
    const double kx = std::max(0.05, transition_ ? 1.0 : view_.zoom_x.at(now_)), ky = std::max(0.05, transition_ ? 1.0 : view_.zoom_y.at(now_));
    const double cx = view_.cx.at(now_), cy = view_.cy.at(now_), dx = view_.dx.at(now_), dy = view_.dy.at(now_);
    const double margin = 40 / std::min(kx, ky); // the screen may shake
    const double left = cx - cx / kx - dx - margin, right = cx + (ScreenWidth - cx) / kx - dx + margin;
    const double top = cy - cy / ky - dy - margin, bottom = cy + (ScreenHeight - cy) / ky - dy + margin;

    DrawItem& black = list.add(DrawKind::Fill);
    black.flags = DrawWorld;
    black.x = static_cast<float>(left), black.y = static_cast<float>(top);
    black.w = static_cast<float>(right - left), black.h = static_cast<float>(bottom - top);
    black.color = 0xFF000000;
    if (const AssetRef sheet = engine_.find_anywhere(battle->tile_file()); sheet.valid()) {
        const int picture = texture({sheet.archive, sheet.file, false, ImageEffect{}});
        for (const auto& t : battle->tiles()) {
            if (t.x >= right || t.x + t.w <= left || t.y >= bottom || t.y + t.h <= top) continue;
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = picture;
            item.flags = DrawWorld;
            item.sx = static_cast<float>(t.sx), item.sy = static_cast<float>(t.sy);
            item.sw = item.w = static_cast<float>(t.w), item.sh = item.h = static_cast<float>(t.h);
            item.x = static_cast<float>(t.x), item.y = static_cast<float>(t.y);
        }
    }
    for (const auto& s : battle->sprites()) {
        const SpmFile* spm = engine_.load_spm(*s.file);
        if (!spm || s.frame < 0 || s.frame >= static_cast<int>(spm->frames.size())) continue;
        for (const SpmPart& p : spm->frames[s.frame].parts) { // 0x6d9060
            if (p.image < 0 || p.image >= static_cast<int>(spm->images.size())) continue;
            const AssetRef ref = engine_.find_anywhere(spm->images[p.image]);
            if (!ref.valid()) continue;
            double x0 = p.dest_left * s.zoom_x, x1 = p.dest_right * s.zoom_x, y0 = p.dest_top * s.zoom_y, y1 = p.dest_bottom * s.zoom_y;
            if (s.flip_x) std::tie(x0, x1) = std::pair{-x1, -x0};
            if (s.flip_y) std::tie(y0, y1) = std::pair{-y1, -y0};
            if (s.x + x1 < left || s.x + x0 > right || s.y + y1 < top || s.y + y0 > bottom) continue;
            const bool flip_x = s.flip_x != ((p.flag & 0x10000000) != 0), flip_y = s.flip_y != ((p.flag & 0x20000000) != 0);
            DrawItem& item = list.add(DrawKind::Sprite);
            item.flags = DrawWorld;
            item.sx = static_cast<float>(p.src_left), item.sy = static_cast<float>(p.src_top);
            item.sw = static_cast<float>(p.src_right - p.src_left), item.sh = static_cast<float>(p.src_bottom - p.src_top);
            item.x = static_cast<float>(s.x + x0), item.y = static_cast<float>(s.y + y0);
            item.w = static_cast<float>(x1 - x0), item.h = static_cast<float>(y1 - y0);
            ImageEffect effect;
            if (s.shadow) { // black, as thick as the picture's own alpha
                item.opacity = static_cast<float>(s.value);
                effect.flags = 1, effect.v1 = 0;
            } else if (s.blit == 0) {
                item.opacity = static_cast<float>(std::clamp(p.alpha, 0, 256) / 256.0 * std::clamp(s.value, 0.0, 1.0));
                const int own = p.flag & 0x0fffffff;
                if (own != 0 && own != 0x80) item.aux = own;
            } else {
                item.opacity = static_cast<float>(std::clamp(s.value, 0.0, 1.0));
                item.aux = s.blit == 0x80 ? 0 : s.blit;
                item.color = s.color;
            }
            item.texture = texture({ref.archive, ref.file, false, effect});
            if (!flip_x && !flip_y) continue;
            item.kind = static_cast<int32_t>(DrawKind::SpriteQuad);
            const float l = flip_x ? item.x + item.w : item.x, r = flip_x ? item.x : item.x + item.w;
            const float t = flip_y ? item.y + item.h : item.y, b = flip_y ? item.y : item.y + item.h;
            const float quad[8] = {l, t, r, t, r, b, l, b};
            std::copy(std::begin(quad), std::end(quad), item.quad);
        }
    }
}

} // namespace nexas
