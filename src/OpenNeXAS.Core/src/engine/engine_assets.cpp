#include "engine/engine_internal.h"

namespace nexas {

// --- Asset resolution ---

// Stand sprites, back to front. Stand.dat row = [char, name, face png, spm, frame]: the sprite
// is that frame of the .spm (base body + expression patches), with its origin (the feet) at
// StandPos.dat[slot].
bool Engine::stand_place(int slot, int& x, int& y) const {
    if (profile_.has_aozora_scene()) {
        // Aozora.exe CStand (0x42ed10 / 0x482868): 33 slots (3 Z-rows x 11 cols), cols 0..1 off-screen.
        static const int kAozoraCols[11] = {-8, 8, -4, 4, -3, 3, -2, 2, -1, 1, 0};
        int col = ((slot % 11) + 11) % 11;
        x = ScreenWidth / 2 + kAozoraCols[col] * ScreenWidth / 8;
        y = 0;
        return true;
    }
    if (slot >= kPlaneStep) slot %= kPlaneStep;
    if (!profile_.is_majikoi_family() || !stand_pos_ ||
        slot < 0 || slot >= stand_pos_->count())
        return false;
    x = stand_pos_->get_int(slot, 0);
    y = stand_pos_->get_int(slot, 1);
    return true;
}

std::vector<std::pair<int, ImageLayer>> Engine::stands() {
    std::vector<std::pair<int, ImageLayer>> result;
    if (!stand_) return result;
    for (const auto& [slot_key, s] : scene_.stands) {
        if (s.row < 0 || s.row >= stand_->count()) continue;
        int x = ScreenWidth / 2;
        int y = ScreenHeight;
        ImageLayer layer;
        const std::string& spm = stand_->get_str(s.row, 3);
        if (profile_.has_aozora_scene() || profile_.generation == Generation::Parfait) {
            if (profile_.has_aozora_scene()) {
                // Aozora.exe CStand (0x42ed10 / 0x4355d0): 33 slots (3 Z-rows × 11 cols), table @ 0x482868.
                static const int kAozoraCols[11] = {-8, 8, -4, 4, -3, 3, -2, 2, -1, 1, 0};
                int col = ((s.slot % 11) + 11) % 11;
                x = ScreenWidth / 2 + kAozoraCols[col] * ScreenWidth / 8;
            } else {
                // Parfait.exe CStand: 14 slots (0..13), X offset table @ 0x460d78.
                // Parfait.exe CStand (0x461d80 / 0x461d9c): 7 stand slots (0..6).
                static const int kParfaitX[7] = {0, -200, 200, -300, 300, -100, 100};
                int idx = ((s.slot % 7) + 7) % 7;
                x = ScreenWidth / 2 + (profile_.is_force() ? 0 : kParfaitX[idx]);
            }
            const SpmFile* ani = !spm.empty() ? load_spm(spm) : nullptr;
            int frame_h = (ani && !ani->frames.empty()) ? (ani->frames[0].bottom - ani->frames[0].top) : 0;
            int base_y = ScreenHeight - frame_h;
            // Parfait CStand (0x425db0:433, 446): face patch uses base_y (600 - frame_h), then the
            // composited stand is placed at base_y + 8.
            y = base_y + profile_.rules.stand_y_offset;
            if (ani) {
                layer.file = spm;
                layer.frame = 0;
            }
            if (profile_.is_platinum() && ani && !ani->frames.empty() && !ani->frames[0].parts.empty()) {
                // 0x413300: where it is in its own picture, as large as the screen; the sides are 160 px off.
                x = ani->frames[0].parts[0].src_left + (s.slot == 1 ? -160 : s.slot == 2 ? 160 : 0);
                y = ani->frames[0].parts[0].src_top;
            }
            layer.mask_file = stand_->get_str(s.row, 1);
            if (ani && ani->version_1) { // Fossette: a frame for every face, laid out around the feet
                y = ScreenHeight;
                layer.frame = stand_->get_int(s.row, 4);
                layer.mask_file.clear();
            }
            if (stand_->columns() >= 8) {
                const std::string& patch = stand_->get_str(s.row, 5);
                if (!patch.empty()) {
                    layer.patch_file = patch;
                    layer.patch_x = stand_->get_int(s.row, 6) - ScreenWidth / 2;
                    layer.patch_y = stand_->get_int(s.row, 7) - base_y;
                }
            }
        } else {
            x = stand_pos_ ? stand_pos_->get_int(s.slot % kPlaneStep, 0) : ScreenWidth / 2;
            y = stand_pos_ ? stand_pos_->get_int(s.slot % kPlaneStep, 1) : ScreenHeight;
            if (!spm.empty() && load_spm(spm)) {
                layer.file = spm;
                layer.frame = stand_->get_int(s.row, 4);
            } else {
                layer.file = stand_->get_str(s.row, 1) + ".png";
            }
        }
        auto off = scene_.stand_offsets.find(s.slot);
        if (off != scene_.stand_offsets.end()) {
            x += off->second.x;
            y += off->second.y;
            layer.move_ms = off->second.move_ms;
            layer.easing = off->second.easing;
        }
        layer.x = x;
        layer.y = y;
        layer.opacity = s.opacity;
        layer.rotate_cycle = s.rotate_cycle;
        layer.fade_ms = s.fade_ms;
        layer.effect = s.effect;
        if ((profile_.has_aozora_scene() || profile_.generation == Generation::Parfait) &&
            layer.effect.kind() == 0 &&
            (profile_.generation != Generation::Parfait || scene_.background_effect.kind() == 0) &&
            visual_ && scene_.background_row >= 0 && scene_.background_row < visual_->count()) {
            int r = visual_->get_int(scene_.background_row, 0);
            int g = visual_->get_int(scene_.background_row, 1);
            int b = visual_->get_int(scene_.background_row, 2);
            if (r >= 0 && g >= 0 && b >= 0 && (r < 255 || g < 255 || b < 255)) {
                layer.effect.flags = (layer.effect.flags & ~0xffff) | 9; // multiply ambient tint
                layer.effect.v1 = std::clamp(r, 0, 255);
                layer.effect.v2 = std::clamp(g, 0, 255);
                layer.effect.v3 = std::clamp(b, 0, 255);
            }
        }
        layer.pulse = s.pulse;
        layer.depth = s.depth;
        layer.depth_ms = s.depth_ms, layer.depth_easing = s.depth_easing;
        layer.spawn_order = s.spawn_order;
        layer.blit = s.blit;
        layer.wave = s.wave;
        layer.blur = s.blur;
        result.emplace_back(s.slot, layer);
    }
    return result;
}

// A script's effect as its exe draws it. ParfaitBlur / ParfaitDusk are numbers of this engine, not of
// the scripts: the other exes know the effects 1..11 and draw any other number plainly (A-1 stands
// 0x4ad682), and the scripts of Majikoi S and A do pass 100.
static ImageEffect exe_effect(ImageEffect effect, Generation generation) {
    effect.flags &= ~ImageEffect::InheritFlag;
    if (generation != Generation::Parfait &&
        (effect.kind() == ImageEffect::ParfaitBlur || effect.kind() == ImageEffect::ParfaitDusk))
        effect.flags &= ~0xffff;
    return effect;
}

// What to draw for an image or SPM layer, relative to the layer position: source rectangles of
// files placed at destination rectangles. Each piece carries the layer's effect, which the UI
// applies to the whole bitmap (apply_effect); flips also mirror the rectangles here.
std::vector<Engine::Piece> Engine::pieces(const ImageLayer& layer, bool raw_frame) {
    std::vector<Piece> pieces;
    ImageEffect effect = exe_effect(layer.effect, profile_.generation);
    if ((profile_.has_aozora_scene() || profile_.generation == Generation::Parfait) && effect.kind() != 0)
        effect.flags |= ImageEffect::LegacyAvgGreyFlag;
    AssetRef mask;
    bool aozora_opaque = profile_.has_aozora_scene() && (layer.flags & 1) != 0;
    if (!layer.mask_file.empty() && !aozora_opaque) mask = find(layer.mask_file, {"Stand", "System"});
    if (layer.is_nmv()) {
        if (const NmvFile* nmv = load_nmv(layer.file); nmv && !nmv->frames.empty()) {
            int fi = std::clamp(layer.frame, 0, static_cast<int>(nmv->frames.size()) - 1);
            AssetRef ref{"@nmv", layer.file + "#" + std::to_string(fi)};
            pieces.push_back({ref, 0, 0, nmv->width, nmv->height, 0, 0, double(nmv->width), double(nmv->height), effect, {}, false});
        }
    } else if (const FntFont* font = layer.text.empty() ? nullptr : load_font(layer.text_font)) {
        char colour[24];
        std::snprintf(colour, sizeof colour, layer.text_gap ? "%06x,%d" : "%06x", static_cast<unsigned>(layer.fill_color & 0xffffff), layer.text_gap);
        const FntFont::Box b = font->box(layer.text, layer.text_gap);
        pieces.push_back({{"@text", layer.text_font + "|" + colour + "|" + layer.text}, 0, 0, b.width, b.height, double(b.left),
                          double(b.top), double(b.width), double(b.height), effect, {}, false});
    } else if (layer.file.rfind("#stand:", 0) == 0) { // Parfait Remake's engine 0x17e: a Stand.dat picture as an object
        const int row = std::atoi(layer.file.c_str() + 7);
        if (stand_ && row >= 0 && row < stand_->count()) {
            ImageLayer of = layer;
            const std::string& spm = stand_->get_str(row, 3);
            const bool animated = !spm.empty() && load_spm(spm);
            of.file = animated ? spm : stand_->get_str(row, 1) + ".png";
            of.frame = animated ? stand_->get_int(row, 4) : 0;
            return this->pieces(still(of));
        }
    } else if ((layer.file.rfind("#visual:", 0) == 0 || layer.file.rfind("#background:", 0) == 0) && visual_) {
        const bool placed = layer.file[1] == 'b'; // a plane's background lies where Visual.dat says
        int vrow = std::atoi(layer.file.c_str() + layer.file.find(':') + 1);
        if (vrow >= 0 && vrow < visual_->count()) {
            AssetRef ref = find(visual_->get_str(vrow, 8), {"Visual", "Bg", "System"});
            int w = 0, h = 0;
            if (ref.valid() && size_of(ref, w, h)) {
                Piece p{ref, 0, 0, w, h, 0, 0, double(w), double(h), effect, mask, false};
                if (placed) p.dx = -visual_->get_int(vrow, 3), p.dy = -visual_->get_int(vrow, 4);
                AssetRef pref = find(visual_->get_str(vrow, 9), {"Visual", "Bg", "System"});
                if (pref.valid()) {
                    p.patch = pref;
                    p.patch_x = visual_->get_int(vrow, 10);
                    p.patch_y = visual_->get_int(vrow, 11);
                }
                pieces.push_back(std::move(p));
            }
        }
    } else if (!layer.is_spm()) {
        AssetRef ref = find(layer.file, {"System", "Visual", "Bg", "Stand", "Effect"});
        int w, h;
        if (ref.valid() && size_of(ref, w, h)) {
            // Aozora CSurface_VFunc05_0044c5e0 / CScriptObject_004286c0: 24-bit BMP uses #000000 color-key
            // unless flags & 1 (opaque blit) is set.
            bool keyed = false;
            if (profile_.has_aozora_scene() && !aozora_opaque && !mask.valid() &&
                lower_ascii(ref.file).size() > 4 && lower_ascii(ref.file.substr(ref.file.size() - 4)) == ".bmp")
                keyed = true;
            pieces.push_back({ref, 0, 0, w, h, 0, 0, double(w), double(h), effect, mask, keyed});
        }
    } else if (const SpmFile* spm = load_spm(layer.file); spm && !spm->frames.empty() &&
               !(profile_.is_parfait_remake() && layer.frame >= static_cast<int>(spm->frames.size()))) { // a frame it lacks: nothing
        int fi = layer.frame;
        if (!raw_frame && spm->is_ani && fi >= 0 && fi < static_cast<int>(spm->animations.size())) {
            int af = spm->animations[fi].frame_at(std::max(0, layer.ani_ticks), true);
            if (af >= 0) fi = af;
        }
        const SpmFrame& frame = spm->frames[std::clamp(fi, 0, static_cast<int>(spm->frames.size()) - 1)];
        for (const auto& part : frame.parts) {
            if (part.image < 0 || part.image >= static_cast<int>(spm->images.size())) continue;
            AssetRef ref = find(spm->images[part.image], {"System", "Stand"});
            if (!ref.valid()) continue;
            int sw = part.src_right - part.src_left, sh = part.src_bottom - part.src_top;
            if (sw <= 0 || sh <= 0) continue;
            AssetRef pmask = aozora_opaque ? AssetRef{} : mask;
            bool keyed = false;
            if (!aozora_opaque && !pmask.valid() && spm->is_ani && lower_ascii(ref.file).size() > 4 &&
                lower_ascii(ref.file.substr(ref.file.size() - 4)) == ".bmp") {
                std::string stem = ref.file.substr(0, ref.file.size() - 4);
                pmask = find(stem + "-msk.fil", {"System", "Stand"});
                if (!pmask.valid()) pmask = find(stem + "-msk.bmp", {"System", "Stand"});
                if (!pmask.valid()) keyed = true; // 24-bit .ani BMP without mask uses #000000 color-key (e.g. Parfait Mouse.bmp)
            }
            if (spm->version_1 && !aozora_opaque && lower_ascii(ref.file).size() > 4 &&
                lower_ascii(ref.file.substr(ref.file.size() - 4)) == ".bmp") {
                if (!pieces.empty() && pieces[0].mask.valid() && !pieces[0].patch.valid()) { // the face, put on the body first
                    pieces[0].patch = ref;
                    pieces[0].patch_x = part.dest_left - static_cast<int>(pieces[0].dx) + pieces[0].sx;
                    pieces[0].patch_y = part.dest_top - static_cast<int>(pieces[0].dy) + pieces[0].sy;
                    continue;
                }
                pmask = find(ref.file.substr(0, ref.file.size() - 4) + ".fil", {"Stand", "System"});
                keyed = !pmask.valid();
            }
            pieces.push_back({ref, part.src_left, part.src_top, sw, sh, double(part.dest_left), double(part.dest_top),
                              double(part.dest_right - part.dest_left), double(part.dest_bottom - part.dest_top), effect, pmask, keyed});
            pieces.back().blit = part.flag & ~0x30000000;
            pieces.back().alpha = part.alpha;
            // A part may be mirrored in its own place: the fighters of Girls Frantic Clan on the player's side.
            int iw = 0, ih = 0;
            if (profile_.is_parfait_remake() && (part.flag & 0x30000000) && size_of(ref, iw, ih)) {
                Piece& p = pieces.back();
                if (part.flag & 0x10000000) p.effect.flags ^= ImageEffect::FlipXFlag, p.sx = iw - (p.sx + p.sw);
                if (part.flag & 0x20000000) p.effect.flags ^= ImageEffect::FlipYFlag, p.sy = ih - (p.sy + p.sh);
            }
        }
    }
    if (!layer.patch_file.empty()) {
        AssetRef pref = find(layer.patch_file, {"Stand", "System"});
        int pw, ph;
        if (pref.valid() && size_of(pref, pw, ph)) {
            if (!pieces.empty()) {
                // Pre-composite Aozora/Parfait stand face diff patch into the body texture before
                // mask & effect (matching CStand_0042ed10), so fading/crossfading fades body + face
                // as one uniform sprite with zero lingering eyes/mouth.
                Piece& base = pieces[0];
                base.patch = pref;
                base.patch_x = layer.patch_x - static_cast<int>(std::lround(base.dx)) + base.sx;
                base.patch_y = layer.patch_y - static_cast<int>(std::lround(base.dy)) + base.sy;
            } else {
                pieces.push_back({pref, 0, 0, pw, ph, double(layer.patch_x), double(layer.patch_y), double(pw), double(ph), effect, {}, true});
            }
        }
    }

    if (layer.cut[2] > layer.cut[0] && !pieces.empty()) { // 0x04b (Dive2 0x6106d0): from the picture's own corner
        double left = pieces[0].dx, top = pieces[0].dy;
        for (const auto& p : pieces) left = std::min(left, p.dx), top = std::min(top, p.dy);
        std::vector<Piece> kept;
        for (Piece p : pieces) {
            const double l = std::max(p.dx, left + layer.cut[0]), r = std::min(p.dx + p.dw, left + layer.cut[2]);
            const double t = std::max(p.dy, top + layer.cut[1]), b = std::min(p.dy + p.dh, top + layer.cut[3]);
            if (r <= l || b <= t || p.dw <= 0 || p.dh <= 0) continue;
            const double kx = p.sw / p.dw, ky = p.sh / p.dh;
            p.sx += static_cast<int>(std::lround((l - p.dx) * kx)), p.sy += static_cast<int>(std::lround((t - p.dy) * ky));
            p.sw = static_cast<int>(std::lround((r - l) * kx)), p.sh = static_cast<int>(std::lround((b - t) * ky));
            p.dx = l - left - layer.cut[0], p.dy = t - top - layer.cut[1], p.dw = r - l, p.dh = b - t;
            kept.push_back(std::move(p));
        }
        pieces = std::move(kept);
    }

    if (!pieces.empty() && (effect.flip_x() || effect.flip_y())) {
        // The exe draws the composed sprite as one quad with swapped texture coordinates, so a flip
        // mirrors the whole sprite inside its bounds; each piece samples the mirrored bitmap.
        double left = pieces[0].dx, right = left + pieces[0].dw, top = pieces[0].dy, bottom = top + pieces[0].dh;
        for (const auto& p : pieces) {
            left = std::min(left, p.dx); right = std::max(right, p.dx + p.dw);
            top = std::min(top, p.dy); bottom = std::max(bottom, p.dy + p.dh);
        }
        for (auto& p : pieces) {
            int w, h;
            if (!size_of(p.ref, w, h)) continue;
            if (effect.flip_x()) { p.sx = w - (p.sx + p.sw); p.dx = left + right - (p.dx + p.dw); }
            if (effect.flip_y()) { p.sy = h - (p.sy + p.sh); p.dy = top + bottom - (p.dy + p.dh); }
        }
    }
    return pieces;
}

static uint8_t paeth_predictor(int a, int b, int c) {
    int p = a + b - c;
    int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return static_cast<uint8_t>((pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c));
}

bool Engine::piece_opaque(const Piece& p, double lx, double ly) {
    if (lx < p.dx || lx >= p.dx + p.dw || ly < p.dy || ly >= p.dy + p.dh || p.dw <= 0 || p.dh <= 0) return false;
    int sx = p.sx + static_cast<int>((lx - p.dx) * p.sw / p.dw);
    int sy = p.sy + static_cast<int>((ly - p.dy) * p.sh / p.dh);
    if (sx < 0 || sy < 0) return false;

    std::string key = p.ref.archive + "/" + p.ref.file + "|" + p.mask.archive + "/" + p.mask.file + (p.keyed ? "|k" : "");
    auto it = alpha_maps_.find(key);
    if (it == alpha_maps_.end()) {
        AlphaMap map;
        int w = 0, h = 0;
        size_of(p.ref, w, h);
        map.w = w, map.h = h;
        if (p.mask.valid() && w > 0 && h > 0) {
            if (auto m = read_file(p.mask.archive, p.mask.file)) {
                if (m->size() >= static_cast<size_t>(w) * h)
                    map.alpha.assign(m->begin(), m->begin() + static_cast<ptrdiff_t>(w) * h);
            }
        } else if (auto d = read_file(p.ref.archive, p.ref.file); d && d->size() >= 33 && w > 0 && h > 0) {
            const uint8_t* b = d->data();
            size_t sz = d->size();
            static const uint8_t kPngSig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
            if (std::memcmp(b, kPngSig, 8) == 0) {
                uint8_t bit_depth = b[24], color_type = b[25];
                std::vector<uint8_t> idat, trns;
                for (size_t pos = 8; pos + 12 <= sz;) {
                    uint32_t len = (uint32_t(b[pos]) << 24) | (uint32_t(b[pos + 1]) << 16) |
                                   (uint32_t(b[pos + 2]) << 8) | uint32_t(b[pos + 3]);
                    if (pos + 12 + len > sz) break;
                    if (std::memcmp(b + pos + 4, "IDAT", 4) == 0)
                        idat.insert(idat.end(), b + pos + 8, b + pos + 8 + len);
                    else if (std::memcmp(b + pos + 4, "tRNS", 4) == 0)
                        trns.assign(b + pos + 8, b + pos + 8 + len);
                    else if (std::memcmp(b + pos + 4, "IEND", 4) == 0)
                        break;
                    pos += 12 + len;
                }
                int bpp = (color_type == 6) ? 4 : (color_type == 4) ? 2 : (color_type == 3 && !trns.empty()) ? 1 : 0;
                if (bit_depth == 8 && bpp > 0 && !idat.empty()) {
                    size_t stride = static_cast<size_t>(w) * bpp;
                    size_t expected = (stride + 1) * static_cast<size_t>(h);
                    auto raw = deflate_decompress(idat.data(), idat.size(), expected);
                    if (raw.size() >= expected) {
                        std::vector<uint8_t> prev(stride, 0), cur(stride, 0);
                        map.alpha.resize(static_cast<size_t>(w) * h, 255);
                        for (int y = 0; y < h; ++y) {
                            const uint8_t* row = raw.data() + static_cast<size_t>(y) * (stride + 1);
                            uint8_t filter = row[0];
                            for (size_t x = 0; x < stride; ++x) {
                                uint8_t v = row[1 + x];
                                uint8_t left = x >= static_cast<size_t>(bpp) ? cur[x - bpp] : 0;
                                uint8_t up = prev[x];
                                uint8_t ul = x >= static_cast<size_t>(bpp) ? prev[x - bpp] : 0;
                                if (filter == 1) v = static_cast<uint8_t>(v + left);
                                else if (filter == 2) v = static_cast<uint8_t>(v + up);
                                else if (filter == 3) v = static_cast<uint8_t>(v + ((int(left) + int(up)) >> 1));
                                else if (filter == 4) v = static_cast<uint8_t>(v + paeth_predictor(left, up, ul));
                                cur[x] = v;
                            }
                            for (int x = 0; x < w; ++x) {
                                uint8_t a = 255;
                                if (color_type == 6) a = cur[static_cast<size_t>(x) * 4 + 3];
                                else if (color_type == 4) a = cur[static_cast<size_t>(x) * 2 + 1];
                                else if (color_type == 3) a = cur[x] < trns.size() ? trns[cur[x]] : 255;
                                map.alpha[static_cast<size_t>(y) * w + x] = a;
                            }
                            prev.swap(cur);
                        }
                    }
                }
            } else if (sz >= 54 && b[0] == 'B' && b[1] == 'M' && p.keyed) {
                int kw = 0, kh = 0;
                auto bgra = decode_keyed_bmp(b, sz, kw, kh);
                if (kw == w && kh == h && bgra.size() >= static_cast<size_t>(w) * h * 4) {
                    map.alpha.resize(static_cast<size_t>(w) * h);
                    for (size_t i = 0; i < map.alpha.size(); ++i) map.alpha[i] = bgra[i * 4 + 3];
                }
            }
        }
        it = alpha_maps_.emplace(std::move(key), std::move(map)).first;
    }
    const AlphaMap& m = it->second;
    if (m.alpha.empty()) return true;
    if (sx >= m.w || sy >= m.h) return false;
    return m.alpha[static_cast<size_t>(sy) * m.w + sx] != 0;
}

Json Engine::layer_pieces(const ImageLayer& layer) {
    Json out = Json::array();
    for (const auto& p : pieces(layer)) {
        Json j = Json::object();
        j["Archive"] = p.ref.archive;
        j["File"] = p.ref.file;
        Json src = Json::array();
        src.push_back(p.sx); src.push_back(p.sy); src.push_back(p.sw); src.push_back(p.sh);
        Json dest = Json::array();
        dest.push_back(p.dx); dest.push_back(p.dy); dest.push_back(p.dw); dest.push_back(p.dh);
        j["Src"] = src;
        j["Dest"] = dest;
        j["Effect"] = effect_to_json(p.effect);
        out.push_back(j);
    }
    return out;
}

// Visual.dat row: [8 params, base file, diff patch file, patch x, patch y]. The patch is a
// 24-bit BMP with black as the transparent colour; a flipped background mirrors its position.
Engine::BackgroundDraw Engine::background(int row, const ImageEffect& in_effect) {
    BackgroundDraw bg;
    if (!visual_ || row < 0 || row >= visual_->count()) return bg;
    bg.effect = exe_effect(in_effect, profile_.generation);
    if ((profile_.has_aozora_scene() || profile_.generation == Generation::Parfait) && bg.effect.kind() != 0)
        bg.effect.flags |= ImageEffect::LegacyAvgGreyFlag | ImageEffect::LegacySepiaScaleFlag;
    bg.spot_bits = scene_.background_spot;
    bg.image = find(visual_->get_str(row, 8), {"Visual", "Bg", "System"});
    bg.patch = find(visual_->get_str(row, 9), {"Visual", "Bg", "System"});
    if (profile_.is_majikoi_family() && visual_->columns() >= 12) { // CVisual, Dive1 0x602d30 (0x602f74..0x60315b)
        bg.origin_x = visual_->get_int(row, 3);
        bg.origin_y = visual_->get_int(row, 4);
        bg.scroll_x = visual_->get_int(row, 5);
        bg.scroll_y = visual_->get_int(row, 6);
        bg.zoom_part = visual_->get_int(row, 7);
        // Counted from the other side in a mirrored picture.
        int w = ScreenWidth, h = ScreenHeight;
        if ((bg.effect.flip_x() || bg.effect.flip_y()) && bg.image.valid() && size_of(bg.image, w, h)) {
            if (bg.effect.flip_x()) bg.origin_x = w - bg.origin_x - ScreenWidth;
            if (bg.effect.flip_y()) bg.origin_y = h - bg.origin_y - ScreenHeight;
        }
    }
    if (bg.patch.valid()) {
        bg.patch_x = visual_->get_int(row, 10);
        bg.patch_y = visual_->get_int(row, 11);
        // Mirrored inside the base picture (+0xb8 / +0xbc: its size, 0x4247b8), not the screen
        // (0x4248ef-0x424911).
        int w, h, bw = ScreenWidth, bh = ScreenHeight;
        if ((bg.effect.flip_x() || bg.effect.flip_y()) && size_of(bg.patch, w, h)) {
            if (bg.image.valid()) size_of(bg.image, bw, bh);
            if (bg.effect.flip_x()) bg.patch_x = bw - bg.patch_x - w;
            if (bg.effect.flip_y()) bg.patch_y = bh - bg.patch_y - h;
        }
    }
    return bg;
}

Json Engine::background_json(int row, const ImageEffect& in_effect) {
    BackgroundDraw bg = background(row, in_effect);
    if (!bg.image.valid() && !bg.patch.valid()) return Json();
    Json j = Json::object();
    j["Row"] = row;
    j["Effect"] = effect_to_json(bg.effect);
    j["Image"] = asset_json(bg.image);
    if (bg.patch.valid()) {
        Json p = asset_json(bg.patch);
        p["X"] = bg.patch_x;
        p["Y"] = bg.patch_y;
        j["Patch"] = p;
    }
    return j;
}

AssetRef Engine::face() {
    const auto& hidden = scene_.hidden_faces;
    if (!hidden.empty() && (hidden.count(-1) || (stand_ && scene_.face_row >= 0 && hidden.count(stand_->get_int(scene_.face_row, 0)))))
        return {};
    // Column 62 of Majikoi's System.dat stands before the file's name here (0x45d3c0), not in the backlog: Sakaagari
    // Hurricane has "#", a larger picture of each face.
    if (const std::string prefix = profile_.generation == Generation::Majikoi ? profile_.text(62, "") : ""; !prefix.empty()) {
        if (!scene_.face_file.empty())
            if (AssetRef large = find(prefix + scene_.face_file, {"Face"}); large.valid()) return large;
        if (stand_ && scene_.face_row >= 0 && scene_.face_row < stand_->count())
            if (AssetRef large = find(prefix + stand_->get_str(scene_.face_row, 2), {"Face"}); large.valid()) return large;
    }
    return face_of(scene_.face_row, scene_.face_file);
}

void Engine::apply_stand_suffix(const std::string& suffix, int fade_ms) {
    if (profile_.is_force()) return apply_force_face(suffix, fade_ms);
    if (suffix.empty() || !vm_ || !vm_->stand_by_suffix) return;
    // Parfait.exe 0x427080:584: @h only applies when a Face portrait (DAT_00e9b6a8) is active.
    if (profile_.generation == Generation::Parfait && scene_.face_row < 0) return;
    int ch = (scene_.face_row >= 0 && vm_->stand_char_id) ? vm_->stand_char_id(scene_.face_row) : scene_.speaker_char;
    int matched = vm_->stand_by_suffix(ch, suffix);
    if (matched < 0) return;
    scene_.face_row = matched;
    scene_.face_file.clear();
    int mch = vm_->stand_char_id ? vm_->stand_char_id(matched) : ch;
    if (mch < 0) return;
    for (auto& [slot, st] : scene_.stands) {
        if (st.row != matched && vm_->stand_char_id && vm_->stand_char_id(st.row) == mch) {
            st.row = matched;
            st.fade_ms = fade_ms;
        }
    }
}

AssetRef Engine::face_of(int row, const std::string& file) const {
    AssetRef face;
    if (!file.empty()) {
        face = find(file, {"Face"});
        if (!face.valid() && file.size() > 4 && lower_ascii(file.substr(file.size() - 4)) == ".png")
            face = find(file.substr(0, file.size() - 4) + ".bmp", {"Face"});
    }
    if (!face.valid() && stand_ && row >= 0 && row < stand_->count()) face = find(stand_->get_str(row, 2), {"Face"});
    return face;
}

bool Engine::face_has_matching_stand() const {
    if (!stand_ || scene_.face_row < 0 || scene_.face_row >= stand_->count()) return false;
    int fch = stand_->get_int(scene_.face_row, 0);
    if (fch < 0) return false;
    for (const auto& [slot, s] : scene_.stands)
        if (s.row >= 0 && s.row < stand_->count() && stand_->get_int(s.row, 0) == fch) return true;
    return false;
}

Json Engine::frame(bool skipping, bool bgm_playing) {
    Json j = Json::object();
    j["Ended"] = vm_->is_ended();
    j["Program"] = vm_->program() ? vm_->program()->name : "";
    j["Background"] = background_json(scene_.background_row, scene_.background_effect);
    j["BackgroundRow"] = scene_.background_row;

    Json stands_json = Json::array();
    for (const auto& [slot, layer] : stands()) {
        Json s = Json::object();
        s["Slot"] = slot;
        s["Layer"] = layer_to_json(layer);
        stands_json.push_back(s);
    }
    j["Stands"] = stands_json;
    Json images = Json::array();
    for (const auto& [id, layer] : scene_.images) {
        Json s = Json::object();
        s["Id"] = id;
        s["Layer"] = layer_to_json(layer);
        images.push_back(s);
    }
    j["Images"] = images;

    j["WindowVisible"] = scene_.window_visible;
    j["Speaker"] = scene_.speaker;
    j["Message"] = message_json(scene_.message);
    j["MessageWasRead"] = scene_.message_was_read;
    j["MessageSerial"] = scene_.message_serial;
    j["Face"] = asset_json(face());

    Json choices = Json::array();
    for (const auto& c : scene_.choices) {
        Json cj = Json::object();
        cj["Value"] = c.value;
        cj["Text"] = c.text;
        choices.push_back(cj);
    }
    j["Choices"] = choices;
    Json buttons = Json::array();
    for (int b : scene_.buttons) buttons.push_back(b);
    j["Buttons"] = buttons;
    j["HistoryCount"] = static_cast<int>(scene_.history.size());
    j["CurtainClosed"] = scene_.curtain_closed;
    j["CurtainColor"] = static_cast<int>(scene_.curtain_color);

    // One-shot events: handed over once.
    j["TransitionMs"] = scene_.transition_ms;
    j["TransitionRule"] = scene_.transition_rule;
    j["TransitionKind"] = scene_.transition_kind;
    j["TransitionDir"] = scene_.transition_dir;
    scene_.transition_ms = 0;
    scene_.transition_rule = 0;
    scene_.transition_kind = scene_.transition_dir = scene_.transition_easing = 0;
    scene_.transition_closes = false;
    j["StandHideMs"] = scene_.stand_hide_ms;
    scene_.stand_hide_ms = 0;
    if (scene_.screen_shake) {
        Json s = Json::object();
        s["Ms"] = scene_.screen_shake->ms;
        s["AmpX"] = scene_.screen_shake->amp_x;
        s["AmpY"] = scene_.screen_shake->amp_y;
        s["PeriodMs"] = scene_.screen_shake->period_ms;
        j["ScreenShake"] = s;
        scene_.screen_shake.reset();
    } else {
        j["ScreenShake"] = Json();
    }
    Json rotations = Json::array();
    for (const auto& [slot, r] : scene_.stand_rotations) {
        Json rj = Json::object();
        rj["Slot"] = slot;
        rj["Angle"] = r.first;
        rj["Ms"] = r.second;
        rotations.push_back(rj);
    }
    j["StandRotations"] = rotations;
    Json shakes = Json::array();
    for (const auto& s : scene_.stand_shakes) {
        Json sj = Json::object();
        sj["Slot"] = s.slot;
        sj["Ms"] = s.ms;
        sj["AmpX"] = s.amp_x;
        sj["AmpY"] = s.amp_y;
        sj["PeriodMs"] = s.period_ms;
        shakes.push_back(sj);
    }
    j["StandShakes"] = shakes;
    scene_.stand_shakes.clear();
    j["Audio"] = process_audio(skipping, bgm_playing);
    return j;
}

Json Engine::history() const {
    Json out = Json::array();
    for (const auto& h : scene_.history) {
        Json j = Json::object();
        j["Speaker"] = h.speaker;
        j["Text"] = h.text;
        j["Voice"] = h.voice;
        out.push_back(j);
    }
    return out;
}

int Engine::hit_button(double x, double y) {
    for (auto it = scene_.buttons.rbegin(); it != scene_.buttons.rend(); ++it) {
        auto found = scene_.images.find(*it);
        if (found == scene_.images.end()) continue;
        const std::pair<int, ImageLayer> shown(*it, still(found->second));
        const auto* layer = &shown;
        if (auto meta = scene_.button_meta.find(*it); meta != scene_.button_meta.end() && meta->second.pixel_hit &&
            !layer->second.is_spm()) { // an .spm has its own hit box
            for (const auto& p : pieces(layer->second))
                if (piece_opaque(p, x - layer->second.x, y - layer->second.y)) return *it;
            continue;
        }
        if (layer->second.is_spm()) {
            if (const SpmFile* spm = load_spm(layer->second.file); spm && !spm->frames.empty()) {
                int fi = std::clamp(layer->second.frame, 0, static_cast<int>(spm->frames.size()) - 1);
                const SpmFrame& f = spm->frames[fi];
                if (f.has_hit) {
                    double left = layer->second.x + f.hit_left, top = layer->second.y + f.hit_top;
                    double right = layer->second.x + f.hit_right, bottom = layer->second.y + f.hit_bottom;
                    if (x >= left && x < right && y >= top && y < bottom) return *it;
                }
            }
        }
        Json pieces = layer_pieces(layer->second);
        for (const auto& p : pieces.items()) {
            const Json& d = p["Dest"];
            double left = layer->second.x + d[0].as_double(), top = layer->second.y + d[1].as_double();
            if (x >= left && x < left + d[2].as_double() && y >= top && y < top + d[3].as_double()) return *it;
        }
    }
    return -1;
}

const std::vector<uint8_t>& Engine::rule_mask(int rule) {
    static const std::vector<uint8_t> none;
    if (rule <= 0) return none;
    auto it = rules_.find(rule);
    if (it != rules_.end()) return it->second;
    char name[32];
    snprintf(name, sizeof(name), "Rule%02d.fil", rule);
    std::vector<uint8_t> mask;
    const size_t n = static_cast<size_t>(ScreenWidth) * ScreenHeight;
    // RuleNN.fil (Majikoi): u32 width, u32 height, one threshold byte per pixel (800x600).
    if (AssetRef rref = find(name, {"System"}); rref.valid()) {
        if (auto data = read_file(rref.archive, rref.file)) {
            auto u32 = [&](size_t o) { return (*data)[o] | ((*data)[o + 1] << 8) | ((*data)[o + 2] << 16) | ((*data)[o + 3] << 24); };
            if (data->size() >= 8 + n && u32(0) == ScreenWidth && u32(4) == ScreenHeight)
                mask.assign(data->begin() + 8, data->begin() + 8 + n);
        }
    } else {
        // FadeFilterNN.fil (Aozora/Parfait): raw 800x600 bytes, no header.
        snprintf(name, sizeof(name), "FadeFilter%02d.fil", rule);
        if (AssetRef fref = find(name, {"System"}); fref.valid()) {
            if (auto fdata = read_file(fref.archive, fref.file); fdata && fdata->size() >= n)
                mask.assign(fdata->begin(), fdata->begin() + n);
        }
    }
    return rules_[rule] = mask;
}

const std::vector<uint8_t>& Engine::curtain_tile() {
    if (curtain_tile_) return *curtain_tile_;
    std::vector<uint8_t> tile;
    // A 24-bit 20x20 BMP (bottom-up unless the height is negative).
    AssetRef cref = find(profile_.is_platinum() ? "BoxFade.bmp" : "CurtainFade.bmp", {"System"});
    if (auto data = cref.valid() ? read_file(cref.archive, cref.file) : std::nullopt) {
        const auto& d = *data;
        auto u32 = [&](size_t o) { return d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (static_cast<uint32_t>(d[o + 3]) << 24); };
        if (d.size() >= 54 && d[0] == 'B' && d[1] == 'M' && (d[28] | (d[29] << 8)) == 24) {
            int w = static_cast<int32_t>(u32(18)), h = static_cast<int32_t>(u32(22));
            uint32_t off = u32(10);
            int rows = h < 0 ? -h : h;
            size_t stride = (static_cast<size_t>(w) * 3 + 3) & ~static_cast<size_t>(3);
            if (w == 20 && rows == 20 && off + stride * rows <= d.size()) {
                tile.resize(20 * 20 * 3);
                for (int y = 0; y < 20; ++y) {
                    size_t row = off + stride * (h < 0 ? y : rows - 1 - y);
                    std::copy(d.begin() + row, d.begin() + row + 60, tile.begin() + y * 60);
                }
            }
        }
    }
    curtain_tile_ = std::move(tile);
    return *curtain_tile_;
}

} // namespace nexas
