#include "game/game_internal.h"
#include <cstdio>

namespace nexas {

// --- Textures and drawing helpers ---

int Game::texture(const TextureKey& key) {
    auto it = texture_ids_.find(key);
    if (it != texture_ids_.end()) return it->second;
    int id = static_cast<int>(textures_.size()) + 1;
    textures_.push_back(key);
    texture_ids_[key] = id;
    return id;
}

Json Game::texture_info(int id) const {
    if (id == MovieTexture) {
        Json j = Json::object();
        j["Movie"] = true;
        return j;
    }
    if (id <= 0 || id > static_cast<int>(textures_.size())) return Json();
    const TextureKey& k = textures_[id - 1];
    Json j = Json::object();
    if (k.archive.empty()) j["Path"] = k.file;
    else {
        j["Archive"] = k.archive;
        j["File"] = k.file;
    }
    j["Keyed"] = k.keyed;
    if (!k.mask_file.empty()) {
        j["MaskArchive"] = k.mask_archive;
        j["MaskFile"] = k.mask_file;
    }
    if (!k.patch_file.empty()) {
        j["PatchArchive"] = k.patch_archive;
        j["PatchFile"] = k.patch_file;
        j["PatchX"] = k.patch_x;
        j["PatchY"] = k.patch_y;
    }
    j["Effect"] = Engine::effect_to_json(k.effect);
    return j;
}

const std::vector<Engine::Piece>& Game::frame_pieces(int frame) {
    auto it = frame_pieces_.find(frame);
    if (it != frame_pieces_.end()) return it->second;
    if (frame < 0 || frame >= 100000) {
        static const std::vector<Engine::Piece> empty;
        return empty;
    }
    ImageLayer layer;
    layer.file = InterfaceSpm;
    layer.frame = frame;
    return frame_pieces_[frame] = engine_.pieces(layer);
}

void Game::draw_frame(DrawList& list, int frame, double x, double y, double opacity, int32_t flags, const ImageEffect& effect) {
    for (const auto& p : frame_pieces(frame)) {
        ImageEffect e = effect.kind() || effect.flip_x() || effect.flip_y() ? effect : p.effect;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, e, p.mask.archive, p.mask.file});
        item.flags = flags;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        // No blit of the caller's own: the part's flag and alpha (CAnime 0x52a330). The part
        // flips (bits 0x30000000) are not used by any Interface.spm part.
        item.opacity = static_cast<float>(opacity * std::clamp(p.alpha, 0, 256) / 256.0);
        if (p.blit != 0 && p.blit != 0x80) item.aux = p.blit;
    }
}

const std::vector<Engine::Piece>& Game::spm_pieces(const std::string& file, int frame) {
    auto key = std::make_pair(file, frame);
    auto it = spm_pieces_.find(key);
    if (it != spm_pieces_.end()) return it->second;
    ImageLayer layer;
    layer.file = file;
    layer.frame = frame;
    return spm_pieces_[key] = frame >= 0 ? engine_.pieces(layer, true) : std::vector<Engine::Piece>{};
}

int Game::spm_frame(const std::string& file, int anim, int64_t ticks) {
    const SpmAnimation* a = engine_.spm_animation(file, anim);
    return a ? a->frame_at(ticks, true) : -1;
}

void Game::draw_spm(DrawList& list, const std::string& file, int frame, double x, double y, double opacity, int32_t blit,
                    uint32_t color) {
    for (const auto& p : spm_pieces(file, frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.aux = blit;
        item.color = color;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity);
    }
}

bool Game::spm_rect(const std::string& file, int frame, double& x0, double& y0, double& x1, double& y1) {
    const auto& pieces = spm_pieces(file, frame);
    if (pieces.empty()) return false;
    x0 = y0 = 1e9;
    x1 = y1 = -1e9;
    for (const auto& p : pieces) {
        x0 = std::min(x0, p.dx), y0 = std::min(y0, p.dy);
        x1 = std::max(x1, p.dx + p.dw), y1 = std::max(y1, p.dy + p.dh);
    }
    return true;
}

void Game::draw_frame_blit(DrawList& list, int frame, double x, double y, int32_t blit, uint32_t color, double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.aux = blit;
        item.color = color;
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x + p.dx); item.y = static_cast<float>(y + p.dy);
        item.w = static_cast<float>(p.dw); item.h = static_cast<float>(p.dh);
        item.opacity = static_cast<float>(opacity);
    }
}

void Game::draw_frame_stretched(DrawList& list, int frame, double x, double y, double w, double h, double opacity) {
    for (const auto& p : frame_pieces(frame)) {
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = texture({p.ref.archive, p.ref.file, p.keyed, p.effect, p.mask.archive, p.mask.file});
        item.sx = static_cast<float>(p.sx); item.sy = static_cast<float>(p.sy);
        item.sw = static_cast<float>(p.sw); item.sh = static_cast<float>(p.sh);
        item.x = static_cast<float>(x); item.y = static_cast<float>(y);
        item.w = static_cast<float>(w); item.h = static_cast<float>(std::max(0.0, h));
        item.opacity = static_cast<float>(opacity);
    }
}

void Game::draw_asset(DrawList& list, const std::string& file, const std::string& mask_file, double x, double y,
                      double opacity, int32_t blit, uint32_t color, bool keyed) {
    AssetRef ref = engine_.find(file, {"System", "Visual", "Bg"});
    if (!ref.valid()) return;
    int w = 0, h = 0;
    if (!engine_.size_of(ref, w, h) || w <= 0 || h <= 0) return;
    AssetRef mref;
    if (!mask_file.empty()) mref = engine_.find(mask_file, {"System", "Visual", "Bg"});
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture({ref.archive, ref.file, keyed && !mref.valid(), {}, mref.archive, mref.file});
    item.aux = blit;
    item.color = color;
    item.sx = 0; item.sy = 0;
    item.sw = static_cast<float>(w); item.sh = static_cast<float>(h);
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(w); item.h = static_cast<float>(h);
    item.opacity = static_cast<float>(opacity);
}

void Game::draw_asset_cropped(DrawList& list, const std::string& file, double sx, double sy, double sw, double sh,
                              double x, double y, double opacity) {
    AssetRef ref = engine_.find(file, {"System", "Visual", "Bg"});
    if (!ref.valid()) return;
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture({ref.archive, ref.file, false, {}});
    item.sx = static_cast<float>(sx); item.sy = static_cast<float>(sy);
    item.sw = static_cast<float>(sw); item.sh = static_cast<float>(sh);
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(sw); item.h = static_cast<float>(sh);
    item.opacity = static_cast<float>(opacity);
}

void Game::draw_texture(DrawList& list, const TextureKey& key, double x, double y, double w, double h, double opacity,
                        int32_t flags) {
    DrawItem& item = list.add(DrawKind::Sprite);
    item.texture = texture(key);
    item.flags = flags;
    item.sw = -1; // whole texture
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(w); item.h = static_cast<float>(h);
    item.opacity = static_cast<float>(opacity);
}

void Game::fill(DrawList& list, double x, double y, double w, double h, uint32_t argb, int32_t flags) {
    DrawItem& item = list.add(DrawKind::Fill);
    item.flags = flags;
    item.x = static_cast<float>(x); item.y = static_cast<float>(y);
    item.w = static_cast<float>(w); item.h = static_cast<float>(h);
    item.color = argb;
}

void Game::toggle_save_bar_pin() {
    save_bar_pinned_ = !save_bar_pinned_;
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        settings_.options[0x1083c] = save_bar_pinned_ ? 1 : 0; // Aozora 0x426b50: DAT_00a8683c
        save_settings();
    }
}

void Game::hide_help() {
    help_text_.clear();
    for (auto& hc : help_chips_)
        if (!hc.closing) hc.closing = true, hc.c = 21, hc.step = 6;
}

void Game::show_help(const std::string& text, double x, double y, bool anchored) {
    if (text.empty() || text == "0" || settings_.option(Settings::HelpRow) != 0) {
        hide_help();
        return;
    }
    if (engine_.is_open() && profile().generation == Generation::Aozora) {
        // Aozora CHelpChip (0x40ff30): font group 9 (14x17), w = bytes*7 + 16, h = 25, clamped to [8, W-8] x [8, H-8].
        int bytes = 0;
        for (char32_t ch : utf8_to_utf32(text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        int gw = layout().aozora_size_groups[9][0] > 0 ? layout().aozora_size_groups[9][0] : 14;
        int gh = layout().aozora_size_groups[9][1] > 0 ? layout().aozora_size_groups[9][1] : 17;
        double w = (gw * bytes) / 2.0 + 16.0;
        double h = gh + 8.0;
        double x0 = std::clamp(anchored ? (x - w * 0.5) : (x - 35.0), 8.0, ScreenWidth - 8.0 - w);
        double y0 = anchored ? std::clamp(y - h * 0.5, 8.0, ScreenHeight - 8.0 - h)
                             : std::clamp(y + 24.0 + h > ScreenHeight - 8.0 ? y - h - 6.0 : y + 24.0, 8.0, ScreenHeight - 8.0 - h);
        // Keep the existing active chip alive when the tooltip text has not changed.
        for (auto& hc : help_chips_) {
            if (!hc.closing && hc.text == text) {
                if (anchored) hc.x0 = x0, hc.y0 = y0;
                return;
            }
        }
        for (auto& hc : help_chips_)
            if (!hc.closing) hc.closing = true, hc.c = 21, hc.step = 6;
        HelpChipView v;
        v.text = text, v.x0 = x0, v.y0 = y0, v.w = w, v.h = h;
        help_chips_.push_back(std::move(v));
        help_text_ = text;
        help_x_ = x;
        help_y_ = y;
        return;
    }
    help_text_ = text;
    help_x_ = x;
    help_y_ = y;
}

void Game::step_help_chips() {
    for (auto& hc : help_chips_) {
        if (hc.step > 0) hc.c += hc.closing ? -hc.step-- : hc.step--;
    }
    help_chips_.erase(std::remove_if(help_chips_.begin(), help_chips_.end(),
                                     [](const HelpChipView& hc) { return hc.closing && hc.step <= 0; }),
                      help_chips_.end());
}

void Game::status(const std::string& text) {
    status_text_ = text;
    status_until_ = now_ + 3000;
}

std::string Game::program_text(const std::string& japanese, int n) const {
    std::string text = program_text(japanese);
    if (auto at = text.find("%d"); at != std::string::npos) text.replace(at, 2, std::to_string(n));
    return text;
}

void Game::info(const std::string& text, bool sticky, bool warn) {
    if (platinum_) return; // it says nothing of the kind
    int64_t frame = now_ * 60 / 1000;
    for (auto& i : infos_)
        if (i.closing < 0) i.closing = frame; // the old one closes (vt+8)
    if (text.empty() || settings_.option(80) != 0) return;
    infos_.push_back({text, ui_colour(profile(), warn ? 18 : sticky ? 17 : 16), sticky, frame, -1});
}

// CInfoMessage (0x45e7c0 / 0x45e890): its box is column 464 × the text's cp932 bytes / 2 + 12 wide
// and column 465 + 8 high at the screen's bottom left; it opens over a mode-2 counter of n = max(1,
// (32 - [0x632ac8]) × 8 / 16) frames (n, n - 1, … to n (n + 1) / 2), the box growing from its middle
// line and 32 px in from each side; it stays 0x80 frames (a sticky one restarts that) and closes
// the same way. The box is interface colour 19 at alpha 0x80 with its outline at 0x100 (device
// methods +0x7c / +0x84); the text (type 0x40) at (6, 600 - h + 4).
void Game::draw_info(DrawList& list) {
    const GameProfile& p = profile();
    bool ao = p.generation == Generation::Aozora;
    int64_t frame = now_ * 60 / 1000;
    // Aozora CInfoMessage (0x410190 / 0x4103d0): fixed 6-frame decelerating counter (total = 21), h = 28, text y = 576.
    const int n = ao ? 6 : menu_frames(8, 16), total = n * (n + 1) / 2;
    auto counter = [&](int64_t k) {
        int t = 0;
        for (int i = 0; i < k && i < n; ++i) t += n - i;
        return static_cast<double>(std::min(t, total)) / total;
    };
    int ao_deco = settings_.option(144) > 0 ? 1 : settings_.option(147) > 0 ? 0 : 2;
    for (auto it = infos_.begin(); it != infos_.end();) {
        Info& in = *it;
        if (in.closing < 0 && !in.sticky && frame - in.start >= n + 0x80) in.closing = frame;
        double f = in.closing >= 0 ? 1 - counter(frame - in.closing) : counter(frame - in.start);
        // The info line's CString (type 0x40, window-type entry 6) has its own 6-frame fade in and
        // out (CInfoMessage::close 0x45eaa0 calls CString::close 0x469b40).
        double tf = std::clamp(static_cast<double>(frame - in.start) / 6.0, 0.0, 1.0);
        if (in.closing >= 0) tf = std::min(tf, std::clamp((6.0 - static_cast<double>(frame - in.closing)) / 6.0, 0.0, 1.0));
        if (in.closing >= 0 && frame - in.closing >= std::max(n, 6)) {
            it = infos_.erase(it);
            continue;
        }
        int bytes = 0;
        for (char32_t ch : utf8_to_utf32(in.text)) bytes += ch < 0x80 || (ch >= 0xFF61 && ch <= 0xFF9F) ? 1 : 2;
        double cw = ao ? 14.0 : p.ui_number(464, 14), ch = ao ? 21.0 : p.ui_number(465, 21);
        double w = cw * bytes / 2 + 12, h = ao ? 28.0 : (ch + 8);
        if (f > 0) {
            double x0 = 32 * f - 32, x1 = w + 32 - 32 * f;
            double y0 = ScreenHeight - h / 2 - h / 2 * f, y1 = ScreenHeight - h / 2 + h / 2 * f;
            uint32_t box = ui_colour(p, 19);
            fill(list, x0, y0, x1 - x0, y1 - y0, static_cast<uint32_t>(0x80 * f) << 24 | box);
            uint32_t edge = static_cast<uint32_t>(std::min(255.0, 256 * f)) << 24 | box;
            fill(list, x0, y0, x1 - x0, 1, edge);
            fill(list, x0, y1 - 1, x1 - x0, 1, edge);
            fill(list, x0, y0, 1, y1 - y0, edge);
            fill(list, x1 - 1, y0, 1, y1 - y0, edge);
            if (f >= 1 && in.closing < 0) {
                // 0x45ea26 / Aozora 0x4101f0: while shown, white is added over the box (blit 0x100) at
                // c < 32 ? 2c : 2 (64 - c), c starting at 0 when opening finishes (frame - in.start - n).
                int c = static_cast<int>(std::max<int64_t>(0, frame - in.start - (ao ? n : 0)) & 63);
                int v = c < 32 ? 2 * c : 2 * (64 - c);
                fill(list, x0, y0, x1 - x0, y1 - y0, static_cast<uint32_t>(std::min(255, v)) << 24 | 0xFFFFFFu);
                list.items.back().aux = 0x100;
            }
        }
        if (tf > 0) {
            TextStyle s;
            s.font_size = ch;
            s.char_width = cw;
            s.max_row_width = ScreenWidth;
            s.outline = 0;
            s.gradient = false;
            s.aozora_shadow = ao;
            s.parfait_deco = ao_deco;
            s.top = s.bottom = 0xFF000000u | in.colour;
            double ty = ao ? 576.0 : (ScreenHeight - h + 4);
            draw_text(list, in.text, s, 6, ty + GlyphTop, tf);
        }
        ++it;
    }
}

std::string Game::thumbnail_path(int slot) const {
    char name[32];
    if (slot == 0) snprintf(name, sizeof(name), "quick.png");
    else snprintf(name, sizeof(name), "save%02d.png", slot);
    std::string dir = engine_.save_dir();
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';
    return dir + name;
}

} // namespace nexas
