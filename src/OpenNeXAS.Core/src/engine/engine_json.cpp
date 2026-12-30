#include "engine/engine_internal.h"

namespace nexas {

// --- JSON helpers ---

Json Engine::effect_to_json(const ImageEffect& e) {
    Json j = Json::object();
    j["Flags"] = e.flags;
    j["V1"] = e.v1;
    j["V2"] = e.v2;
    j["V3"] = e.v3;
    return j;
}

// 0x05c / 0x134 keep a sprite's wave in its record (layers 0x57f148 + 0x1c4 × layer, +0x134 …;
// stands 0x6286a8 + 0xe4 × slot, +0xa0 …), which a load puts back into the sprite's counters at
// their values (0x4551e0): the wave goes on, its phases from 0.
Json wave_to_json(const SpriteWave& w) {
    Json j = Json::array();
    for (int v : {w.a_amp, w.a_freq, w.a_speed, w.b_amp, w.b_freq, w.b_speed}) j.push_back(v);
    if (w.raster_type != 0 || w.noise != 0) j.push_back(w.raster_type);
    if (w.noise != 0) j.push_back(w.noise), j.push_back(w.noise_rate);
    return j;
}

SpriteWave wave_from_json(const Json& j) {
    SpriteWave w;
    int* f[] = {&w.a_amp, &w.a_freq, &w.a_speed, &w.b_amp, &w.b_freq, &w.b_speed};
    for (int i = 0; i < 6; ++i) *f[i] = j[i].as_int();
    if (j.size() >= 7) w.raster_type = j[6].as_int();
    if (j.size() >= 9) w.noise = j[7].as_int(), w.noise_rate = j[8].as_int();
    w.a_serial = w.b_serial = 1;
    return w;
}

Json blur_to_json(const SpriteBlur& b) {
    Json j = Json::array();
    for (int v : {b.pattern, b.strength, b.distance, b.copies}) j.push_back(v);
    return j;
}

SpriteBlur blur_from_json(const Json& j) {
    SpriteBlur b;
    b.pattern = j[0].as_int(), b.strength = j[1].as_int(), b.distance = j[2].as_int(), b.copies = j[3].as_int();
    return b;
}

// 0x139 per-slot afterimage record (0x628770 + slot × 0xe4).
Json afterimage_to_json(const Afterimage& a) {
    Json j = Json::object();
    j["Interval"] = a.interval;
    j["Order"] = a.order;
    j["Life"] = a.life;
    j["LifeEasing"] = a.life_easing;
    j["Blit"] = a.blit;
    j["P"] = a.p;
    j["Q"] = a.q;
    j["R"] = a.r;
    return j;
}

Afterimage afterimage_from_json(const Json& j) {
    Afterimage a;
    a.interval = j["Interval"].as_int();
    a.order = j["Order"].as_int();
    a.life = j["Life"].as_int();
    a.life_easing = j["LifeEasing"].as_int();
    a.blit = j["Blit"].as_int(0x80);
    a.p = j["P"].as_int();
    a.q = j["Q"].as_int();
    a.r = j["R"].as_int();
    if (a.interval > 0 && a.p > 0) a.serial = 1;
    return a;
}

Json Engine::pulse_to_json(const Pulse& p) {
    Json j = Json::object();
    j["From"] = p.from;
    j["To"] = p.to;
    j["PeriodMs"] = p.period_ms;
    j["Serial"] = p.serial;
    if (p.linear_triangle) j["LinearTriangle"] = true;
    return j;
}

Pulse Engine::pulse_from_json(const Json& j) {
    return Pulse{j["From"].as_double(1), j["To"].as_double(1), j["PeriodMs"].as_int(), j["Serial"].as_int(),
                 j["LinearTriangle"].as_bool(false)};
}

ImageEffect Engine::effect_from_json(const Json& j) {
    return ImageEffect{j["Flags"].as_int(), j["V1"].as_int(100), j["V2"].as_int(100), j["V3"].as_int(100)};
}

Json Engine::layer_to_json(const ImageLayer& l) {
    Json j = Json::object();
    j["File"] = l.file;
    j["X"] = l.x;
    j["Y"] = l.y;
    j["Frame"] = l.frame;
    if (l.step >= 0) j["Step"] = l.step;
    if (!l.text.empty()) j["Text"] = l.text, j["TextFont"] = l.text_font, j["TextColor"] = static_cast<int>(l.fill_color);
    if (l.text_gap != 0) j["TextGap"] = l.text_gap;
    if (l.drift_x != 0 || l.drift_y != 0) j["DriftX"] = l.drift_x, j["DriftY"] = l.drift_y;
    if (l.speed != 0) j["Speed"] = l.speed, j["Direction"] = l.direction;
    if (l.flip_bits != 0) j["Flip"] = l.flip_bits;
    if (l.args066[0] != 0 || l.args066[1] != 0 || l.args066[2] != 0 || l.args066[3] != 0) {
        Json clip = Json::array();
        for (int v : l.args066) clip.push_back(v);
        j["Clip"] = clip;
    }
    j["PutX"] = l.put_x;
    j["PutY"] = l.put_y;
    j["Flags"] = l.flags;
    j["Opacity"] = l.opacity;
    j["FadeMs"] = l.fade_ms;
    j["FadeEasing"] = l.fade_easing;
    j["Blit"] = l.blit;
    j["MoveMs"] = l.move_ms;
    j["Easing"] = l.easing;
    j["ScaleX"] = l.scale_x;
    j["ScaleY"] = l.scale_y;
    j["ScaleMs"] = l.scale_ms;
    j["Angle"] = l.angle;
    j["CenterX"] = l.center_x;
    j["CenterY"] = l.center_y;
    j["RotateMs"] = l.rotate_ms;
    j["Effect"] = effect_to_json(l.effect);
    j["Pulse"] = pulse_to_json(l.pulse);
    j["Wave"] = wave_to_json(l.wave);
    if (l.blur.strength != 0) j["Blur"] = blur_to_json(l.blur);
    if (l.cut[2] > l.cut[0]) {
        Json cut = Json::array();
        for (int v : l.cut) cut.push_back(v);
        j["Cut"] = cut;
    }
    j["Value081A"] = l.value081_a;
    j["Value081B"] = l.value081_b;
    // The rest of the exe's layer record (0x57f148 + 0x1c4 n) that 0x4551e0 rebuilds the sprite from.
    j["Yaw"] = l.yaw;
    j["Pitch"] = l.pitch;
    j["TurnMs"] = l.turn_ms;
    j["RotateCycle"] = pulse_to_json(l.rotate_cycle);
    j["Depth"] = l.depth;
    j["ScalePulseX"] = pulse_to_json(l.scale_pulse_x);
    j["ScalePulseY"] = pulse_to_json(l.scale_pulse_y);
    if (l.bg_overlay) j["BgOverlay"] = true;
    // 0x06b tiling flags, kept with the layer like the exe's whole-record save copy
    // (Dive1 slot 0x06a -> 0x6261c0: record +0x75/+0x76, sprite +0x628/+0x629).
    if (l.tile_x) j["TileX"] = true;
    if (l.tile_y) j["TileY"] = true;
    if (l.spin_rate != 0) j["SpinRate"] = l.spin_rate;
    if (l.after.interval > 0 && l.after.p > 0) j["Afterimage"] = afterimage_to_json(l.after);
    if (l.shake_endless) {
        j["ShakeFlags"] = l.shake_flags;
        j["ShakeAmp"] = l.shake_amp;
        j["ShakePeriod"] = l.shake_period;
    }
    return j;
}

ImageLayer Engine::layer_from_json(const Json& j) {
    ImageLayer l;
    l.file = j["File"].as_string();
    l.x = j["X"].as_int();
    l.y = j["Y"].as_int();
    l.frame = j["Frame"].as_int();
    l.step = j["Step"].as_int(-1);
    if (j.has("Text")) l.text = j["Text"].as_string(), l.text_font = j["TextFont"].as_string(), l.fill_color = static_cast<uint32_t>(j["TextColor"].as_int());
    l.text_gap = j["TextGap"].as_int();
    l.drift_x = j["DriftX"].as_int(), l.drift_y = j["DriftY"].as_int();
    l.speed = j["Speed"].as_int(), l.direction = j["Direction"].as_int();
    l.flip_bits = j["Flip"].as_int();
    if (j.has("Clip") && j["Clip"].size() == 4)
        for (size_t k = 0; k < 4; ++k) l.args066[k] = j["Clip"][k].as_int();
    l.put_x = j.has("PutX") ? j["PutX"].as_int() : l.x;
    l.put_y = j.has("PutY") ? j["PutY"].as_int() : l.y;
    l.flags = j["Flags"].as_int();
    l.opacity = j["Opacity"].as_double(1);
    l.fade_ms = j["FadeMs"].as_int();
    l.fade_easing = j["FadeEasing"].as_int();
    l.blit = j["Blit"].as_int(0x80);
    l.move_ms = j["MoveMs"].as_int();
    l.easing = j["Easing"].as_int();
    l.scale_x = j["ScaleX"].as_double(1);
    l.scale_y = j["ScaleY"].as_double(1);
    l.scale_ms = j["ScaleMs"].as_int();
    l.angle = j["Angle"].as_double();
    l.center_x = j["CenterX"].as_int(-999999);
    l.center_y = j["CenterY"].as_int(-999999);
    l.rotate_ms = j["RotateMs"].as_int();
    l.value081_a = j["Value081A"].as_int();
    l.value081_b = j["Value081B"].as_int();
    if (j.has("Effect")) l.effect = effect_from_json(j["Effect"]);
    if (j.has("Pulse")) l.pulse = pulse_from_json(j["Pulse"]);
    else l.effect = ImageEffect{0, 0, 0, 0};
    if (j.has("Wave")) l.wave = wave_from_json(j["Wave"]);
    if (j.has("Blur")) l.blur = blur_from_json(j["Blur"]);
    if (j.has("Cut"))
        for (int k = 0; k < 4; ++k) l.cut[k] = j["Cut"][k].as_int();
    l.yaw = j["Yaw"].as_double();
    l.pitch = j["Pitch"].as_double();
    l.turn_ms = j["TurnMs"].as_int();
    if (j.has("RotateCycle")) l.rotate_cycle = pulse_from_json(j["RotateCycle"]);
    l.depth = j["Depth"].as_int(100);
    if (j.has("ScalePulseX")) l.scale_pulse_x = pulse_from_json(j["ScalePulseX"]);
    if (j.has("ScalePulseY")) l.scale_pulse_y = pulse_from_json(j["ScalePulseY"]);
    l.bg_overlay = j["BgOverlay"].as_bool(false);
    // Optional and type-strict: missing (legacy saves) or non-bool values stay untiled.
    l.tile_x = j["TileX"].as_bool(false);
    l.tile_y = j["TileY"].as_bool(false);
    if (j.has("SpinRate")) l.spin_rate = j["SpinRate"].as_int();
    if (j.has("Afterimage")) l.after = afterimage_from_json(j["Afterimage"]);
    if (j.has("ShakeAmp")) {
        l.shake_endless = true;
        l.shake_flags = j["ShakeFlags"].as_int(), l.shake_amp = j["ShakeAmp"].as_int(), l.shake_period = j["ShakePeriod"].as_int();
    }
    return l;
}

Json asset_json(const AssetRef& ref) {
    if (!ref.valid()) return Json();
    Json j = Json::object();
    j["Archive"] = ref.archive;
    j["File"] = ref.file;
    return j;
}

Json message_json(const MessageText& m) {
    Json j = Json::object();
    j["Text"] = utf32_to_utf8(m.text);
    j["Source"] = m.source;
    Json pause = Json::array();
    for (int p : m.pause) pause.push_back(p);
    j["Pause"] = pause;
    if (!m.sizes.empty()) {
        Json sizes = Json::array();
        for (const auto& s : m.sizes) {
            Json pair = Json::array();
            pair.push_back(s.width);
            pair.push_back(s.height);
            sizes.push_back(pair);
        }
        j["Sizes"] = sizes;
    } else {
        j["Sizes"] = Json();
    }
    j["Voice"] = m.voice;
    j["Face"] = m.face;
    j["End"] = static_cast<int>(m.end);
    j["ShownBefore"] = m.shown_before;
    return j;
}

} // namespace nexas
