// BALDR SKY Steam 0x106 mosaic: numeric renderer checks for mosaic_blend_level
// (Dive1 0x5c98f1..0x5c992a) and save round-trip checks for the BALDR-gated
// mosaic_level key (legacy saves without it read level 0).
// Build/run via tests/baldr_mosaic.py <core-build-dir> <game-dir>: the driver
// compiles this file against an existing core build and passes a fresh
// temporary save directory as argv[2]. Prints nothing; exit 0 = pass, otherwise
// a distinct case number.
#include "engine.h"
#include "game.h"
#include "json.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

using namespace nexas;

static std::vector<uint8_t> make_buf(int w, int h) {
    std::vector<uint8_t> b(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t* p = b.data() + (static_cast<size_t>(y) * w + x) * 4;
            p[0] = static_cast<uint8_t>(x + 16 * y);
            p[1] = static_cast<uint8_t>(255 - x - 8 * y);
            p[2] = static_cast<uint8_t>(x * y);
            p[3] = 255;
        }
    return b;
}

static const uint8_t* px(const std::vector<uint8_t>& b, int w, int x, int y) {
    return b.data() + (static_cast<size_t>(y) * w + x) * 4;
}

static bool same_px(const uint8_t* a, const uint8_t* b) {
    return std::memcmp(a, b, 4) == 0;
}

int main(int argc, char** argv) {
    if (argc < 3) return 1;
    // 8x6, level 0 and negative: unchanged.
    {
        auto orig = make_buf(8, 6);
        auto b = orig;
        mosaic_blend_level(b.data(), 8, 6, 0);
        if (b != orig) return 2;
        mosaic_blend_level(b.data(), 8, 6, -5);
        if (b != orig) return 3;
    }
    // 8x6, level 1: small 4x3; dst(x,y) = orig(2*(x/2), 2*(y/2)).
    {
        auto orig = make_buf(8, 6);
        auto b = orig;
        mosaic_blend_level(b.data(), 8, 6, 1);
        for (int y = 0; y < 6; ++y)
            for (int x = 0; x < 8; ++x)
                if (!same_px(px(b, 8, x, y), px(orig, 8, 2 * (x / 2), 2 * (y / 2)))) return 4;
        if (!same_px(px(b, 8, 1, 0), px(orig, 8, 0, 0))) return 5;
        if (!same_px(px(b, 8, 7, 5), px(orig, 8, 6, 4))) return 6;
        // Clearing (level 0) leaves the mosaicked picture as it was.
        auto cleared = b;
        mosaic_blend_level(b.data(), 8, 6, 0);
        if (b != cleared) return 7;
    }
    // INT_MAX level: divisor widened, no overflow; collapses to 1x1 at orig(0,0).
    {
        auto orig = make_buf(8, 6);
        auto b = orig;
        mosaic_blend_level(b.data(), 8, 6, INT_MAX);
        for (int y = 0; y < 6; ++y)
            for (int x = 0; x < 8; ++x)
                if (!same_px(px(b, 8, x, y), px(orig, 8, 0, 0))) return 8;
    }
    // 800x600, level 16 (largest divisor in the observed calls is 51): spot checks
    // against the stretch sampling i * src / dst on both passes.
    {
        const int w = 800, h = 600, level = 16;
        auto orig = make_buf(w, h);
        auto b = orig;
        mosaic_blend_level(b.data(), w, h, level);
        int sw = w / (level + 1), sh = h / (level + 1);
        auto expected = [&](int x, int y) {
            return px(orig, w, (x * sw / w) * w / sw, (y * sh / h) * h / sh);
        };
        const int spots[][2] = {{0, 0}, {17, 0}, {400, 300}, {799, 599}, {46, 34}};
        for (auto& s : spots)
            if (!same_px(px(b, w, s[0], s[1]), expected(s[0], s[1]))) return 9;
    }
    // 800x600, level 50 (max observed): small 15x11, same spot formula.
    {
        const int w = 800, h = 600, level = 50;
        auto orig = make_buf(w, h);
        auto b = orig;
        mosaic_blend_level(b.data(), w, h, level);
        int sw = w / (level + 1), sh = h / (level + 1);
        auto expected = [&](int x, int y) {
            return px(orig, w, (x * sw / w) * w / sw, (y * sh / h) * h / sh);
        };
        const int spots[][2] = {{0, 0}, {400, 300}, {799, 599}, {53, 54}};
        for (auto& s : spots)
            if (!same_px(px(b, w, s[0], s[1]), expected(s[0], s[1]))) return 34;
        if (b == orig) return 35;
    }
    // Save round-trips (BALDR profile of the given game folder).
    {
        Engine e;
        if (!e.open(argv[1], argv[2])) return 10;
        if (!e.start(e.profile().boot_script, e.profile().boot_function)) return 11;
        for (int i = 0; i < 20; ++i) e.run();
        e.scene().screen.mosaic_level = 33;
        e.scene().screen.mosaic_ms = 123;
        Json save = e.capture(false);
        Json& scr = save["Scene"]["Screen"];
        if (!scr.has("mosaic_level") || scr["mosaic_level"].as_int(-1) != 33) return 12;
        if (scr.has("mosaic_ms")) return 13;
        auto drop_key = [](Json s, const char* key) {
            auto obj = s["Scene"]["Screen"].members();
            obj.erase(key);
            s["Scene"]["Screen"] = Json(obj);
            return s;
        };
        // Legacy save without the key: level reads the default 0.
        e.scene().screen.mosaic_level = 7;
        if (!e.restore(drop_key(save, "mosaic_level"))) return 14;
        if (e.scene().screen.mosaic_level != 0) return 15;
        // Malformed (non-number) value: reads the default 0, no crash.
        Json bad = save;
        bad["Scene"]["Screen"]["mosaic_level"] = Json("bad");
        if (!e.restore(bad)) return 16;
        if (e.scene().screen.mosaic_level != 0) return 17;
        // INT_MAX round-trips as a number; the renderer handles it (case 8 above).
        Json big = save;
        big["Scene"]["Screen"]["mosaic_level"] = Json(INT_MAX);
        if (!e.restore(big)) return 18;
        if (e.scene().screen.mosaic_level != INT_MAX) return 19;
        // Negative stored raw (renderer gates <= 0, as the exe cmp does).
        Json neg = save;
        neg["Scene"]["Screen"]["mosaic_level"] = Json(-7);
        if (!e.restore(neg)) return 20;
        if (e.scene().screen.mosaic_level != -7) return 21;
        // Ordinary round-trip.
        Json ok = save;
        ok["Scene"]["Screen"]["mosaic_level"] = Json(16);
        if (!e.restore(ok)) return 22;
        if (e.scene().screen.mosaic_level != 16) return 23;
        if (e.scene().screen.mosaic_ms != 0) return 24;
        // Out-of-range / non-finite / fractional raw doubles fall back to 0
        // (validated before any narrowing cast on load).
        auto with_level = [&](Json v) {
            Json s = save;
            s["Scene"]["Screen"]["mosaic_level"] = v;
            return s;
        };
        const double inf = std::numeric_limits<double>::infinity();
        const struct { Json value; int level; int code; } bad_levels[] = {
            {Json(1e300), 0, 25}, {Json(-1e300), 0, 26},
            {Json(inf), 0, 27}, {Json(-inf), 0, 28},
            {Json(16.5), 0, 29}, {Json(16.0), 16, 30},
            {Json(-7.25), 0, 31},
        };
        for (auto& c : bad_levels) {
            if (!e.restore(with_level(c.value))) return c.code;
            if (e.scene().screen.mosaic_level != c.level) return c.code + 100;
        }
    }
    // Real screen_blend overlap order through the public transition_blend:
    // mosaic (level 50) must run BEFORE the trail feedback (alpha 128, zoom 256),
    // as in the exe (mosaic 0x5c98f1, trail 0x5c9995). Expected images are computed
    // here from the sampling formulas; the two orders differ because the trail
    // zoom resamples spatially. Also covers present()/load clearing of the level.
    {
        const int w = 800, h = 600;
        auto mosaic_expected = [&](const std::vector<uint8_t>& src, int level) {
            auto out = src;
            mosaic_blend_level(out.data(), w, h, level);
            return out;
        };
        auto blit = [](int d, int s, int v) {
            if (v <= 0) return d;
            if (v >= 256) return s;
            if (v == 128) return (s >> 1) + (d >> 1);
            return s + (((d - s) * (256 - v)) >> 8);
        };
        auto trail_expected = [&](const std::vector<uint8_t>& cur,
                                  const std::vector<uint8_t>& prev, int alpha, int zoom) {
            std::vector<uint8_t> out(cur.size());
            double scale = (256.0 + std::max(-24, zoom)) / 256.0;
            for (int y = 0; y < h; ++y) {
                int sy = static_cast<int>(std::floor((y - h / 2.0) / scale + h / 2.0));
                for (int x = 0; x < w; ++x) {
                    int sx = static_cast<int>(std::floor((x - w / 2.0) / scale + w / 2.0));
                    uint8_t* o = out.data() + (static_cast<size_t>(y) * w + x) * 4;
                    bool inside = sx >= 0 && sx < w && sy >= 0 && sy < h;
                    const uint8_t* c = px(cur, w, x, y); // cur is taken at the dst pixel
                    const uint8_t* p = inside ? px(prev, w, sx, sy) : nullptr;
                    for (int ch = 0; ch < 3; ++ch)
                        o[ch] = static_cast<uint8_t>(blit(p ? p[ch] : 0, c[ch], alpha));
                    o[3] = 255;
                }
            }
            return out;
        };
        Game g;
        std::string settings = std::string(argv[2]) + "/settings.json";
        if (!g.open(argv[1], argv[2], settings)) return 40;
        if (!g.start_script(g.profile().boot_script, g.profile().boot_function)) return 45;
        auto& scr = g.engine().scene().screen;
        scr.mosaic_level = 50;
        scr.mosaic_ms = 0;
        scr.mosaic_serial = 1;
        scr.trail_alpha = 128;
        scr.trail_ms = 0;
        scr.trail_zoom = 256;
        scr.trail_speed = 0;
        scr.trail_angle = 0;
        if (!g.engine().save_to(3, false)) return 46;
        scr.mosaic_level = 0; // prove the load below is what stamps the view
        scr.trail_alpha = 256;
        scr.trail_zoom = 0;
        if (!g.load_slot(3)) return 47; // restore + present(): stamps both tweens
        auto pic_a = make_buf(w, h);
        std::vector<uint8_t> pic_b(pic_a.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint8_t* p = pic_b.data() + (static_cast<size_t>(y) * w + x) * 4;
                p[0] = static_cast<uint8_t>(255 - (x & 255));
                p[1] = static_cast<uint8_t>(y & 255);
                p[2] = static_cast<uint8_t>((x ^ y) & 255);
                p[3] = 255;
            }
        int aux = Game::ExeBlend | (Game::BlendScreen << 24);
        auto exp_a = mosaic_expected(pic_a, 50);
        std::vector<uint8_t> dst1(pic_a.size()), dst2(pic_a.size());
        g.transition_blend(aux, 0, pic_a.data(), nullptr, dst1.data(), w * h);
        if (dst1 != exp_a) return 41; // trail seeds its frame with the mosaicked picture
        g.transition_blend(aux, 0, pic_b.data(), nullptr, dst2.data(), w * h);
        auto exp_new = trail_expected(mosaic_expected(pic_b, 50), exp_a, 128, 256);
        if (dst2 != exp_new) return 42;
        auto exp_old = mosaic_expected(trail_expected(pic_b, pic_a, 128, 256), 50);
        int diff = 0;
        for (size_t i = 0; i < dst2.size(); ++i) diff += dst2[i] != exp_old[i];
        if (diff == 0) return 43; // orders indistinguishable here: test would prove nothing
        // Malformed-load clearing: a raw 1e300 level falls back to 0 on restore;
        // saving that state and loading it must clear the view mosaic tween in
        // present(), leaving only the trail feedback over the plain picture.
        {
            Json sv = g.engine().capture(false);
            sv["Scene"]["Screen"]["mosaic_level"] = Json(1e300);
            if (!g.engine().restore(sv)) return 48;
            if (g.engine().scene().screen.mosaic_level != 0) return 49;
            if (!g.engine().save_to(3, false)) return 50;
            if (!g.load_slot(3)) return 51;
        }
        std::vector<uint8_t> dst3(pic_b.size());
        g.transition_blend(aux, 0, pic_b.data(), nullptr, dst3.data(), w * h);
        // show_restored clears the trail frame on load, so this call only seeds it:
        // the result is the plain picture iff the mosaic tween was cleared.
        if (dst3 != pic_b) return 44;
    }
    return 0;
}
