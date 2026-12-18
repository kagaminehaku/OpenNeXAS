#include "draw.h"
#include "scene.h"
#include "text_layout.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace nexas;

static std::string full(int n) {
    std::string s;
    for (int i = 0; i < n; ++i) s += "\xE3\x81\x82"; // synthetic fullwidth glyph
    return s;
}

static bool near(double a, double b, double eps = 0.02) { return std::fabs(a - b) <= eps; }

static TextStyle baldr_style(bool ruby) {
    std::vector<CharSize> groups = {
        {64, 0}, {18, 22}, {20, 24}, {22, 26}, {27, 36}, {28, 42}, {32, 48},
        {12, 12}, {22, 30}, {22, 30}, {12, 12}, {14, 21}, {14, 17}, {24, 28}, {18, 24}};
    MessageText::set_dialect(MessageText::Dialect::Majikoi);
    MessageText::set_size_groups(groups);
    TextStyle s;
    s.font_size = 26;
    s.char_width = 22;
    s.row_pitch = 35;
    s.max_row_width = 600;
    s.kinsoku = true;
    s.hang_indent = true;
    s.ruby_w = 12;
    s.ruby_h = 12;
    s.ruby_gap = 0;
    s.baldr_ruby = ruby;
    return s;
}

struct BaseItem { double x, y, sx, sy; int len; };
struct ReadItem { double x, y, sx, sy; };

static void split_draw(const DrawList& list, std::vector<BaseItem>& bases, std::vector<ReadItem>& reads) {
    for (const auto& it : list.items) {
        if (it.kind != static_cast<int32_t>(DrawKind::Text)) continue;
        if (it.sy > 20.0f) bases.push_back({it.x, it.y, it.sx, it.sy, it.length});
        else reads.push_back({it.x, it.y, it.sx, it.sy});
    }
}

static int check_case1() {
    TextStyle s = baldr_style(true);
    MessageText m = MessageText::parse(full(20) + "@r" + full(1) + "@" + full(4) + "@" + full(1), nullptr);
    auto runs = layout_text(m.text, m.sizes, s, &m.rubies);
    if (m.rubies.size() != 1 || runs.size() != 3) {
        printf("case1 layout: runs=%zu (want 3) rubies=%zu (want 1)\n", runs.size(), m.rubies.size());
        return 1;
    }
    if (!(runs[0].start == 0 && runs[0].text.size() == 20 && near(runs[0].x, 0) && near(runs[0].y, 0) &&
          runs[1].start == 20 && runs[1].text.size() == 1 && near(runs[1].x, 453) && near(runs[1].y, 0) &&
          runs[2].start == 21 && runs[2].text.size() == 1 && near(runs[2].x, 488) && near(runs[2].y, 0) &&
          runs.back().row == 0)) {
        printf("case1 layout mismatch: ");
        for (const auto& r : runs) printf("[start=%d len=%zu x=%.2f y=%.2f row=%d] ", r.start, r.text.size(), r.x, r.y, r.row);
        printf("\n");
        return 1;
    }
    DrawList list;
    draw_text(list, m.text, m.sizes, s, 0, 0, 1 << 30, 1, 0, &m.rubies);
    std::vector<BaseItem> bases;
    std::vector<ReadItem> reads;
    split_draw(list, bases, reads);
    if (bases.size() != 3 || reads.size() != 4) {
        printf("case1 draw counts: base=%zu (want 3) read=%zu (want 4)\n", bases.size(), reads.size());
        return 1;
    }
    const double bx[3] = {0, 453, 488};
    for (int i = 0; i < 3; ++i)
        if (!near(bases[i].x, bx[i]) || !near(bases[i].y, 0) || !near(bases[i].sx, 22) || !near(bases[i].sy, 26)) {
            printf("case1 base[%d]: x=%.2f y=%.2f sx=%.2f sy=%.2f (want x=%.2f)\n", i, bases[i].x, bases[i].y, bases[i].sx, bases[i].sy, bx[i]);
            return 1;
        }
    const double rx[4] = {440, 452, 464, 476};
    for (int i = 0; i < 4; ++i)
        if (!near(reads[i].x, rx[i]) || !near(reads[i].y, -12) || !near(reads[i].sx, 12) || !near(reads[i].sy, 12)) {
            printf("case1 read[%d]: x=%.2f y=%.2f sx=%.2f sy=%.2f (want x=%.2f y=-12)\n", i, reads[i].x, reads[i].y, reads[i].sx, reads[i].sy, rx[i]);
            return 1;
        }
    return 0;
}

static int check_case2() {
    TextStyle s = baldr_style(true);
    MessageText m = MessageText::parse(full(26) + "@r" + full(1) + "@" + full(4) + "@" + full(1), nullptr);
    auto runs = layout_text(m.text, m.sizes, s, &m.rubies);
    if (m.rubies.size() != 1 || runs.size() != 28) {
        printf("case2 layout: runs=%zu (want 28) rubies=%zu (want 1)\n", runs.size(), m.rubies.size());
        return 1;
    }
    const double k = 600.0 / 572.0;
    for (int j = 0; j < 26; ++j) {
        const auto& r = runs[j];
        if (!(r.start == j && r.text.size() == 1 && r.row == 0 && near(r.y, 0) && near(r.x, j * 22.0 * k) && near(r.w, 22) && near(r.h, 26))) {
            printf("case2 row0[%d]: start=%d len=%zu row=%d x=%.3f y=%.2f (want x=%.3f y=0)\n", j, r.start, r.text.size(), r.row, r.x, r.y, j * 22.0 * k);
            return 1;
        }
    }
    if (!(runs[26].start == 26 && runs[26].text.size() == 1 && runs[26].row == 1 && near(runs[26].x, 13) && near(runs[26].y, 35) &&
          runs[27].start == 27 && runs[27].text.size() == 1 && runs[27].row == 1 && near(runs[27].x, 48) && near(runs[27].y, 35))) {
        printf("case2 row1: base(start=%d x=%.2f y=%.2f row=%d) next(start=%d x=%.2f y=%.2f row=%d)\n",
               runs[26].start, runs[26].x, runs[26].y, runs[26].row, runs[27].start, runs[27].x, runs[27].y, runs[27].row);
        return 1;
    }
    DrawList list;
    draw_text(list, m.text, m.sizes, s, 0, 0, 1 << 30, 1, 0, &m.rubies);
    std::vector<BaseItem> bases;
    std::vector<ReadItem> reads;
    split_draw(list, bases, reads);
    if (bases.size() != 28 || reads.size() != 4) {
        printf("case2 draw counts: base=%zu (want 28) read=%zu (want 4)\n", bases.size(), reads.size());
        return 1;
    }
    for (int j = 0; j < 26; ++j)
        if (!near(bases[j].x, j * 22.0 * k) || !near(bases[j].y, 0) || !near(bases[j].sx, 22) || !near(bases[j].sy, 26)) {
            printf("case2 base[%d]: x=%.3f y=%.2f (want x=%.3f y=0)\n", j, bases[j].x, bases[j].y, j * 22.0 * k);
            return 1;
        }
    if (!near(bases[26].x, 13) || !near(bases[26].y, 35) || !near(bases[27].x, 48) || !near(bases[27].y, 35)) {
        printf("case2 row1 draw: base x=%.2f y=%.2f next x=%.2f y=%.2f (want 13/35 and 48/35)\n",
               bases[26].x, bases[26].y, bases[27].x, bases[27].y);
        return 1;
    }
    const double rx[4] = {0, 12, 24, 36};
    for (int i = 0; i < 4; ++i)
        if (!near(reads[i].x, rx[i]) || !near(reads[i].y, 23) || !near(reads[i].sx, 12) || !near(reads[i].sy, 12)) {
            printf("case2 read[%d]: x=%.2f y=%.2f (want x=%.2f y=23)\n", i, reads[i].x, reads[i].y, rx[i]);
            return 1;
        }
    return 0;
}

static int check_case3() {
    TextStyle s = baldr_style(true);
    MessageText m = MessageText::parse(full(26) + "@r" + full(2) + "@" + full(1) + "@" + full(1), nullptr);
    auto runs = layout_text(m.text, m.sizes, s, &m.rubies);
    if (m.rubies.size() != 1 || runs.size() != 27) {
        printf("case3 layout: runs=%zu (want 27) rubies=%zu (want 1)\n", runs.size(), m.rubies.size());
        return 1;
    }
    const double k = 600.0 / 572.0;
    for (int j = 0; j < 26; ++j)
        if (!(runs[j].start == j && runs[j].text.size() == 1 && runs[j].row == 0 && near(runs[j].x, j * 22.0 * k) && near(runs[j].y, 0))) {
            printf("case3 row0[%d]: start=%d len=%zu row=%d x=%.3f y=%.2f\n", j, runs[j].start, runs[j].text.size(), runs[j].row, runs[j].x, runs[j].y);
            return 1;
        }
    const auto& r = runs[26];
    if (!(r.start == 26 && r.text.size() == 3 && r.row == 1 && near(r.x, 0) && near(r.y, 35))) {
        printf("case3 row1: start=%d len=%zu row=%d x=%.2f y=%.2f (want start=26 len=3 row=1 x=0 y=35)\n", r.start, r.text.size(), r.row, r.x, r.y);
        return 1;
    }
    DrawList list;
    draw_text(list, m.text, m.sizes, s, 0, 0, 1 << 30, 1, 0, &m.rubies);
    std::vector<BaseItem> bases;
    std::vector<ReadItem> reads;
    split_draw(list, bases, reads);
    if (bases.size() != 27 || reads.size() != 1) {
        printf("case3 draw counts: base=%zu (want 27) read=%zu (want 1)\n", bases.size(), reads.size());
        return 1;
    }
    if (!near(bases[26].x, 0) || !near(bases[26].y, 35) || !near(bases[26].len, 9) ||
        !near(reads[0].x, 16) || !near(reads[0].y, 23) || !near(reads[0].sx, 12) || !near(reads[0].sy, 12)) {
        printf("case3 draw: row1 base x=%.2f y=%.2f len=%d; read x=%.2f y=%.2f (want base 0/35 len9, read 16/23)\n",
               bases[26].x, bases[26].y, bases[26].len, reads[0].x, reads[0].y);
        return 1;
    }
    return 0;
}

static int check_isolation() {
    if (TextStyle{}.baldr_ruby) {
        printf("isolation: default baldr_ruby is set\n");
        return 1;
    }
    TextStyle s = baldr_style(false);
    MessageText m = MessageText::parse(full(20) + "@r" + full(1) + "@" + full(4) + "@" + full(1), nullptr);
    auto runs = layout_text(m.text, m.sizes, s, &m.rubies);
    if (runs.size() != 1 || runs[0].start != 0 || runs[0].text.size() != 22 || !near(runs[0].x, 0) || runs.back().row != 0) {
        printf("isolation layout: runs=%zu (want 1) len=%zu (want 22) row=%d (want 0)\n",
               runs.size(), runs.empty() ? 0 : runs[0].text.size(), runs.empty() ? -1 : runs.back().row);
        return 1;
    }
    DrawList list;
    draw_text(list, m.text, m.sizes, s, 0, 0, 1 << 30, 1, 0, &m.rubies);
    std::vector<BaseItem> bases;
    std::vector<ReadItem> reads;
    split_draw(list, bases, reads);
    if (bases.size() != 1 || reads.size() != 4 || !near(bases[0].x, 0) || !near(reads[0].x, 427)) {
        printf("isolation draw: base=%zu (want 1) read=%zu (want 4) read0.x=%.2f (want 427)\n",
               bases.size(), reads.size(), reads.empty() ? 0 : reads[0].x);
        return 1;
    }
    return 0;
}

int main() {
    int failures = 0;
    failures += check_case1();
    failures += check_case2();
    failures += check_case3();
    failures += check_isolation();
    if (failures) {
        printf("text_layout_ruby: %d failed\n", failures);
        return 1;
    }
    printf("text_layout_ruby: 4 passed\n");
    return 0;
}
