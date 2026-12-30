// How BALDR FORCE's fights are drawn: the ground, the things and the machines by their y, the gauges.
#include "fight.h"
#include "screen_size.h"

#include <algorithm>
#include <cmath>

namespace nexas::force {

namespace {

enum DrawBlit { // of a piece (0x413480)
    FlipX = 1, FlipY = 2, Half = 4, Add = 8, Subtract = 0x10, Dither = 0x20, Alpha = 0x40, AddAlpha = 0x80, Level = 0x200,
    AddHalf = 0x400, AddQuarter = 0x800, SubtractHalf = 0x1000, SubtractQuarter = 0x2000, Tint = 0x10000, AddTint = 0x20000, SubtractTint = 0x40000
};

uint32_t tint(int value, int value2) {
    const auto part = [](int v) { return static_cast<uint32_t>(std::clamp(v, 0, 31) * 255 / 31); };
    return 0xff000000u | part(value & 255) << 16 | part(value >> 8 & 255) << 8 | part(value2 & 255);
}

} // namespace

void Fight::draw_map(DrawList& list) const {
    const std::string file = "Bmp/Map/" + map_->ground + ".grp";
    int width = 0, height = 0;
    const int picture = files_.texture ? files_.texture(file, 2) : -1;
    if (picture < 0 || !files_.size || !files_.size(file, width, height) || width < MapFile::Cell) return;
    constexpr int Cell = MapFile::Cell;
    const int across = width / Cell;
    const double k = 256.0 / look_.zoom_x, ky = 256.0 / look_.zoom_y;
    const int c0 = std::max(0, look_.left / Cell), r0 = std::max(0, look_.top / Cell);
    const int c1 = std::min(map_->columns - 1, (look_.left + (ScreenSize::width * look_.zoom_x >> 8)) / Cell);
    const int r1 = std::min(map_->rows - 1, (look_.top + (ScreenSize::height * look_.zoom_y >> 8)) / Cell);
    for (int r = r0; r <= r1; ++r)
        for (int c = c0; c <= c1;) {
            const int tile = map_->tiles[static_cast<size_t>(r) * map_->columns + c];
            int n = 1;
            while (c + n <= c1 && (tile + n) % across && map_->tiles[static_cast<size_t>(r) * map_->columns + c + n] == tile + n) ++n;
            DrawItem& item = list.add(DrawKind::Sprite);
            item.texture = picture;
            item.flags = DrawWorld;
            item.sx = static_cast<float>(tile % across * Cell), item.sy = static_cast<float>(tile / across * Cell);
            item.sw = static_cast<float>(n * Cell), item.sh = Cell;
            item.x = static_cast<float>((c * Cell - look_.left) * k), item.y = static_cast<float>((r * Cell - look_.top) * ky);
            item.w = static_cast<float>(n * Cell * k), item.h = static_cast<float>(Cell * ky);
            c += n;
        }
}

void Fight::draw_sprite(DrawList& list, const Sprite& s, int under, int cut) const {
    const auto* frame = s.now();
    if (!frame || !s.shown || !files_.texture) return;
    const double kx = 256.0 / look_.zoom_x, ky = 256.0 / look_.zoom_y;
    const int turn = frame->blit ^ s.blit;
    const std::string where = s.file == (effect_file_ ? &*effect_file_ : nullptr) ? "Bmp/Effect/" : s.file == (thing_file_ ? &*thing_file_ : nullptr) ? "Bmp/Map/" : "Bmp/Meka/";
    const auto put = [&](double x, double y, double w, double h, const SpriteFile::Box& from, int blit, const std::string& file, bool black) -> DrawItem* {
        const double sx = (x - look_.left) * kx, sy = (y - look_.top) * ky;
        w *= kx, h *= ky;
        if (w <= 0 || h <= 0 || sx >= ScreenSize::w || sy >= ScreenSize::h || sx + w <= 0 || sy + h <= 0) return nullptr;
        const int picture = files_.texture(file, black ? 1 : 0);
        if (picture < 0) return nullptr;
        const bool fx = blit & FlipX, fy = blit & FlipY;
        DrawItem& item = list.add(fx || fy ? DrawKind::SpriteQuad : DrawKind::Sprite);
        item.texture = picture;
        item.flags = DrawWorld;
        item.sx = static_cast<float>(from.left), item.sy = static_cast<float>(from.top);
        item.sw = static_cast<float>(from.right - from.left), item.sh = static_cast<float>(from.bottom - from.top);
        item.x = static_cast<float>(sx), item.y = static_cast<float>(sy), item.w = static_cast<float>(w), item.h = static_cast<float>(h);
        if (fx || fy) {
            const float l = fx ? item.x + item.w : item.x, r = fx ? item.x : item.x + item.w;
            const float t = fy ? item.y + item.h : item.y, b = fy ? item.y : item.y + item.h;
            const float quad[8] = {l, t, r, t, r, b, l, b};
            std::copy(std::begin(quad), std::end(quad), item.quad);
        }
        return &item;
    };
    struct Part {
        double x, y, w, h;
        SpriteFile::Box from;
        int blit;
        const std::string* file;
    };
    std::vector<Part> parts;
    for (size_t i = 0; i < frame->pieces.size(); ++i) {
        const auto& p = frame->pieces[i];
        if (p.picture < 0 || p.picture >= static_cast<int>(s.file->pictures.size())) continue;
        auto to = p.to, from = p.from;
        if (i == 0 && cut != None) to.bottom = to.top + cut, from.top = from.bottom - cut;
        const int w = to.right - to.left, h = to.bottom - to.top;
        const int left = turn & FlipX ? -to.right : to.left, top = turn & FlipY ? -to.bottom : to.top;
        const int blit = (s.blit & ~3) ? ((p.blit ^ frame->blit) & 3) ^ s.blit : p.blit ^ ((frame->blit ^ s.blit) & 3);
        parts.push_back({left * s.width / 256.0, top * s.height / 256.0, w * s.width / 256.0, h * s.height / 256.0, from, blit, &s.file->pictures[p.picture]});
    }
    if (under) { // its shadow on the ground: a flat one or its whole shape
        const double flat = under == 1 ? std::min(s.height / 2, 127) / static_cast<double>(std::max(1, s.height)) : 1;
        for (const auto& p : parts)
            if (DrawItem* item = put(s.x + p.x, s.y + p.y * flat, p.w, p.h * flat, p.from, p.blit & 3, where + *p.file + ".grp", true)) item->opacity = 0.5f;
    }
    for (auto& p : parts) {
        if (s.clipped) { // what is under the ground is not seen
            if (s.z - p.y <= 0) continue;
            if (const double below = p.y + p.h - s.z; below > 0) {
                const int off = static_cast<int>(below * 256 / std::max(1, s.height));
                p.h -= below;
                if (p.blit & FlipY) p.from.top += off;
                else p.from.bottom -= off;
            }
        }
        const double x = s.x + p.x, y = s.y - s.z + p.y;
        const int b = p.blit, v = s.value;
        const std::string file = where + *p.file + ".grp";
        const auto plain = [&](float opacity, int aux) {
            if (DrawItem* item = put(x, y, p.w, p.h, p.from, b, file, false)) item->opacity = opacity, item->aux = aux;
        };
        const auto coloured = [&](int aux) {
            if (DrawItem* item = put(x, y, p.w, p.h, p.from, b, file, false)) item->aux = aux, item->color = tint(v, s.value2);
        };
        const auto shape = [&](float opacity) {
            if (DrawItem* item = put(x, y, p.w, p.h, p.from, b, file, true)) item->opacity = opacity;
        };
        if (b & Tint) {
            shape(1);
            coloured(0x2000);
        } else if (b & AddTint) {
            coloured(0x2000);
        } else if (b & SubtractTint) {
            plain(std::max({v & 255, v >> 8 & 255, s.value2 & 255}) / 31.0f, 0x200);
        } else if (b & Level) {
            if (v <= 0) shape(1);
            else if (v < 31) plain(v / 31.0f, 0x10);
            else if (v == 31) plain(1, 0);
            else plain(std::min(1.0f, (v - 31) / 31.0f), 0x20);
        } else if (b & Add) {
            plain(1, 0x100);
        } else if (b & AddAlpha) {
            if (v > 0) plain(std::min(v, 31) / 31.0f, 0x100);
        } else if (b & AddHalf) {
            plain(0.5f, 0x100);
        } else if (b & AddQuarter) {
            plain(0.25f, 0x100);
        } else if (b & (Subtract | SubtractHalf | SubtractQuarter)) {
            plain(b & Subtract ? 1.0f : b & SubtractHalf ? 0.5f : 0.25f, 0x200);
        } else if (b & Alpha) {
            if (v > 0) plain(std::min(v, 31) / 31.0f, 0);
        } else if (b & Dither) {
            if (v > 0) plain(std::min(v, 15) / 15.0f, 0);
        } else if (b & Half) {
            plain(0.5f, 0);
        } else {
            plain(1, 0);
        }
    }
}

void Fight::draw(DrawList& list) const {
    if (!entered_) return;
    DrawItem& black = list.add(DrawKind::Fill);
    black.flags = DrawWorld;
    black.w = static_cast<float>(ScreenSize::w), black.h = static_cast<float>(ScreenSize::h);
    black.color = 0xff000000;
    if (!map_) return;
    draw_map(list);
    struct One {
        const Sprite* sprite;
        int under, cut;
    };
    std::vector<One> all;
    for (const auto& p : props_) all.push_back({&p.sprite, 0, p.seen});
    for (const auto& t : things_)
        if (t->alive && t->sprite.shown) all.push_back({&t->sprite, t->under, None});
    std::stable_sort(all.begin(), all.end(), [](const One& a, const One& b) {
        return a.sprite->order != b.sprite->order ? a.sprite->order > b.sprite->order : a.sprite->y < b.sprite->y;
    });
    for (const auto& one : all) draw_sprite(list, *one.sprite, one.under, one.cut);
    if (fighting_ || show_.on) draw_gauges(list);
}

// 0x44f680: a panel for each machine, ours on the left, theirs on the right; the player's hits and score.
void Fight::draw_gauges(DrawList& list) const {
    const std::string parts = "Bmp/BatParts/Parts.grp", faces = "Bmp/BatParts/MekaPnl.grp", pilots = "Bmp/BatParts/PilotPnl.grp";
    const auto put = [&](const std::string& file, int x, int y, int left, int top, int right, int bottom) {
        if (right <= left || bottom <= top) return;
        const int picture = files_.texture ? files_.texture(file, 0) : -1;
        if (picture < 0) return;
        DrawItem& item = list.add(DrawKind::Sprite);
        item.texture = picture;
        item.sx = static_cast<float>(left), item.sy = static_cast<float>(top);
        item.sw = item.w = static_cast<float>(right - left), item.sh = item.h = static_cast<float>(bottom - top);
        item.x = static_cast<float>(x), item.y = static_cast<float>(y);
    };
    int rows[2] = {};
    for (const Thing* m : machines_) {
        if (!m || !m->alive) continue;
        const int side = m->team == 1 ? 1 : 0, row = rows[side]++;
        if (row >= 10) continue;
        const auto& c = m->machine;
        const int x = side ? 452 : 4, y = (show_.on ? 244 + 192 * show_.top / ShowTop : 436) - 40 * row;
        put(parts, x, y, 0, 40, 184, 80);
        const int cell = m->character;
        put(pilots, x, y, cell % 10 * 48 + 4, cell / 10 * 48 + 4, cell % 10 * 48 + 44, cell / 10 * 48 + 44);
        put(parts, x, y, 0, 0, 184, 40);
        if (!machine_info(cell).small) put(parts, x + 40, y + 3, cell / 24 * 84, 144 + cell % 24 * 8, cell / 24 * 84 + 84, 152 + cell % 24 * 8);
        // Its life: what this bar has left, over the colour of the next one.
        const int life = std::clamp(c.life >> 4, 0, 130), bars = std::max(0, c.bars);
        if (c.bars > 0) put(parts, x + 40 + life, y + 17, 200 + life, bars * 7, 330, bars * 7 + 7);
        if (c.bars >= 0) put(parts, x + 40, y + 17, 200, (bars + 1) * 7, 200 + life, (bars + 1) * 7 + 7);
        const int heat = std::min(c.heat, FullHeat), hot = c.heat >= FullHeat ? 84 : c.combo ? 77 : 91;
        put(parts, x + 40, y + 29, 200, hot, 200 + heat, hot + 7);
        const int force = c.gauge * 32 / FullGauge, full = c.gauge >= FullGauge ? 244 : 228;
        put(parts, x + 169, y + 36 - force, full, 368 - force, full + 11, 368);
    }
}

} // namespace nexas::force
