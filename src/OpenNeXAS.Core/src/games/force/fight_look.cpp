// What is seen of a map in BALDR FORCE's fights: whom it follows, how it shakes and how near it is.
#include "fight.h"
#include "screen_size.h"

#include <algorithm>
#include <cstdlib>

namespace nexas::force {

void Fight::follow(int mode, Thing* first, Thing* second, int limit) {
    look_.follows = mode;
    if (first) look_.first = first;
    if (second) look_.second = second;
    if (limit != None) look_.limit_x = look_.limit_y = limit;
}

void Fight::look_at(int& x, int& y) const {
    const auto& v = look_;
    x = v.x, y = v.y;
    if (v.follows == 1) {
        x = v.to_x, y = v.to_y;
        return;
    }
    if (v.follows < 2 || !good(v.first)) return;
    const Thing& a = *v.first;
    const int half = a.tall >> 1;
    x = a.x, y = a.y - half - a.z;
    if (v.follows == 2 || !good(v.second)) return;
    const Thing& b = *v.second;
    const auto within = [](int d, int limit) { return limit < 0 ? 0 : std::clamp(d, -limit, limit); };
    const int dx = within((b.x - a.x) >> 1, v.limit_x);
    const int dy = within((b.y - b.z - a.y + a.z - (b.tall >> 1) + half) >> 1, v.limit_y);
    x = a.x + dx;
    y = a.y - a.z + dy - (dy > 0 ? half : 0);
}

void Fight::put_look(int x, int y) {
    look_.x = x, look_.y = y;
    look_.fx = static_cast<int64_t>(x) * 65536, look_.fy = static_cast<int64_t>(y) * 65536;
    const int speed = look_.speed, step = look_.speed_step;
    look_.speed_step = 0;
    if (look_.follows == 1) look_.to_x = x, look_.to_y = y;
    const int follows = look_.follows;
    look_.follows = 0;
    step_look();
    look_.follows = follows, look_.speed = speed, look_.speed_step = step;
}

void Fight::shake(int x, int y, int strength, int time) {
    auto& v = look_;
    const int w = ScreenSize::width * v.zoom_x >> 8, h = ScreenSize::height * v.zoom_y >> 8;
    if (x < v.left || y < v.top || x > v.left + w || y > v.top + h) return;
    time = std::max(2, time >> 1);
    if (strength > v.hold) v.hold = strength + 1;
    v.quake = time > v.quake ? time : v.quake + (time >> 2);
}

void Fight::steady() {
    look_.hold = look_.held = look_.quake = look_.quake_now = 0;
    look_.quake_loss = 1024;
}

void Fight::zoom(int from, int to, int step, int back) {
    auto& v = look_;
    const auto seen = [](int value) { return 256 - ((value - 256) >> 1); };
    if (from != None) v.zoom_x = v.zoom_y = seen(from);
    if (to != None) v.zoom_to_x = v.zoom_to_y = seen(to);
    if (step != None) v.zoom_step_x = v.zoom_step_y = v.zoom_x < v.zoom_to_x && step > 1 ? step >> 1 : step;
    if (back != None) v.zoom_back_x = v.zoom_back_y = v.zoom_to_x < 256 && back > 1 ? back >> 1 : back;
    const int by = std::abs(v.zoom_step_x);
    v.zoom_step_x = v.zoom_step_y = v.zoom_x < v.zoom_to_x ? by : -by;
}

void Fight::step_look() {
    auto& v = look_;
    if (!map_) return;
    // Nearer and farther (0x422b70), back to the whole at the end.
    const auto nearer = [](int& now, int& to, int& step, int back) {
        now += step;
        if ((step > 0 && now >= to) || (step < 0 && now <= to)) {
            now = to;
            if (to == 256) {
                step = 0;
                return;
            }
            to = 256;
            step = now < 256 ? std::abs(back) : -std::abs(back);
        }
    };
    nearer(v.zoom_x, v.zoom_to_x, v.zoom_step_x, v.zoom_back_x);
    nearer(v.zoom_y, v.zoom_to_y, v.zoom_step_y, v.zoom_back_y);
    // How it shakes (0x41e7c0).
    v.quake_now = frame_ & 1 ? v.quake : -v.quake;
    if (v.quake) {
        v.quake_loss = std::max(1024, v.quake_loss - 32);
        v.quake = std::max(0, v.quake - std::max(1, v.quake / (v.quake_loss >> 8)));
    }
    // Where it goes (0x41ead0).
    int x, y;
    look_at(x, y);
    if (v.speed == 999) {
        v.fx = static_cast<int64_t>(x) * 65536, v.fy = static_cast<int64_t>(y) * 65536;
    } else {
        const int way = angle(v.x, v.y, x, y);
        const auto go = [&](int now, int to, int64_t& at, int part) {
            if (now == to) return;
            at += static_cast<int64_t>(part) * v.speed;
            const int next = static_cast<int>(at >> 16);
            if ((now < to && next > to) || (now > to && next < to)) at = static_cast<int64_t>(to) * 65536;
        };
        go(v.x, x, v.fx, cosine(way));
        go(v.y, y, v.fy, sine(way));
        if (v.speed != v.speed_to) {
            v.speed += v.speed_step;
            if ((v.speed_step > 0 && v.speed > v.speed_to) || (v.speed_step < 0 && v.speed < v.speed_to)) v.speed = v.speed_to;
        }
    }
    v.x = static_cast<int>(v.fx >> 16), v.y = static_cast<int>(v.fy >> 16);
    const int w = ScreenSize::width * v.zoom_x >> 8, h = (v.high ? v.high : ScreenSize::height) * v.zoom_y >> 8;
    const auto inside = [&](int& at, int64_t& fine, int low, int high) {
        if (low > high) low = high = (low + high) / 2;
        const int put = std::clamp(at, low, high);
        if (put != at) at = put, fine = static_cast<int64_t>(put) * 65536;
    };
    inside(v.x, v.fx, area_.left + w / 2, area_.right - w / 2);
    inside(v.y, v.fy, area_.top + h / 2, area_.bottom - h / 2);
    int64_t unused = 0;
    int shown = v.y + v.quake_now;
    inside(shown, unused, area_.top + h / 2, area_.bottom - h / 2);
    v.left = v.x - w / 2;
    v.top = shown - h / 2 - (v.down * v.zoom_y >> 8);
    v.there = std::abs(v.x - x) <= 1 && std::abs(v.y - y) <= 1;
}

} // namespace nexas::force
