// BALDR SKY occupied-slot ShowImage/ShowSpm (Steam 0x44/0x45 -> Dive1 table slots
// 0x43/0x44 -> 0x626fa0/0x627150): the record is rewritten, but the existing
// sprite keeps its look; later explicit layer actions still apply to it, and
// removal/restore behave as before. Synthetic Game/ScriptVm checks; no game files.
// Built by the opt-in baldr_sprite_reuse_test CMake target. Prints nothing;
// exit 0 = pass, otherwise a distinct case number.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <deque>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#define private public
#include "game.h"
#include "opcodes.h"
#include "script_vm.h"
#include "script_program.h"
#undef private

using namespace nexas;

namespace {

struct AV {
    bool str = false;
    int v = 0;
    AV(int x) : str(false), v(x) {}
    AV(const char* s) : str(true), v(0) { s_ = s; }
    std::string s_;
};

struct Rig {
    Game g;
    ScriptProgram prog;
    ScriptVm vm;

    explicit Rig(bool baldr) : vm([this](const std::string&) { return &prog; }, g.engine_.scene()) {
        g.engine_.archives_["dummy"];
        g.engine_.profile_.generation = Generation::Majikoi;
        g.engine_.profile_.id = baldr ? "BALDRSKYDIVE2" : "MAJIKOI1";
        vm.baldr_sky = baldr;
        prog.functions[0] = 0;
        // Synthetic size lookup mirroring Engine::layer_size reading the layer it is given.
        vm.layer_size = [](const ImageLayer& l) -> std::pair<int, int> {
            if (l.file == "A.img") return {100, 50};
            if (l.file == "B.img") return {400, 300};
            return {320, 240};
        };
    }

    void begin() {
        prog.ops = {op::FuncStart};
        prog.operands = {0};
        prog.strings.clear();
    }
    int strIndex(const std::string& s) {
        for (size_t i = 0; i < prog.strings.size(); ++i)
            if (prog.strings[i] == s) return static_cast<int>(i);
        prog.strings.push_back(s);
        return static_cast<int>(prog.strings.size() - 1);
    }
    void call(uint32_t id, std::vector<AV> args) {
        for (const AV& a : args) {
            int v = a.str ? strIndex(a.s_) : a.v;
            prog.ops.push_back(op::LoadImm);
            prog.operands.push_back(static_cast<uint32_t>(v));
            prog.ops.push_back(op::PushArg);
            prog.operands.push_back(a.str ? 1u : 0u);
        }
        prog.ops.push_back(op::Call);
        prog.operands.push_back(id | (static_cast<uint32_t>(args.size()) << 16));
    }
    void run() {
        prog.ops.push_back(op::Return);
        prog.operands.push_back(0);
        if (!vm.start("test.bin", 0)) return;
        vm.run();
        frame();
    }
    void call1(uint32_t id, std::vector<AV> args) {
        begin();
        call(id, std::move(args));
        run();
    }
    void frame() {
        SceneState& sc = g.engine_.scene();
        for (const auto& q : sc.queued_actions) {
            if (q.kind != QueuedSpriteAction::Kind::Clear || q.is_stand) continue;
            if (auto it = g.layer_views_.find(q.target); it != g.layer_views_.end()) g.step_queue(it->second, true);
        }
        g.action_done_.assign(sc.queued_actions.size(), 0);
        g.run_sprite_actions(sc, true);
        g.update_images();
        g.run_sprite_actions(sc, false);
        sc.queued_actions.clear();
    }
    void tick(int ms) {
        g.now_ += ms;
        frame();
    }
    SceneState& sc() { return g.engine_.scene(); }
    const ImageLayer* viewLayer(int id) {
        auto it = g.layer_views_.find(id);
        return it == g.layer_views_.end() ? nullptr : &it->second.layer;
    }
};

} // namespace

int main(int argc, char**) {
    (void)argc;
    // 1: empty slot creates a sprite from the record.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {4, AV("A.img"), 16, 65, 20, 8});
        r.run();
        const auto& rec = r.sc().images.at(4);
        auto* v = r.viewLayer(4);
        if (!v || rec.file != "A.img" || rec.frame != 16 || rec.x != 65 || rec.y != 20 ||
            v->file != "A.img" || v->frame != 16 || v->x != 65 || v->y != 20) return 1;
        if (rec.live) return 30; // ordinary empty-slot show creates no snapshot
    }
    // 2: ordinary occupied ShowSpm rewrites the record but keeps the old sprite,
    // its position after an earlier move, and its hidden opacity; explicit actions
    // after the reuse still change the old sprite; frame/hide/show all apply.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {4, AV("A.img"), 16, 65, 20, 8});
        r.run();
        int serial = r.sc().images.at(4).sprite_serial;
        r.call1(0x64, {4, 0, 3, 0, 0, 0});       // FadeLayer hide
        r.call1(0x4f, {4, 0, 465, 220, 0, 0});   // MoveLayer
        if (r.sc().images.at(4).x != 465 || r.sc().images.at(4).y != 220) return 2;
        // Same VM run: occupied ShowSpm then explicit actions.
        r.begin();
        r.call(0x45, {4, AV("B.img"), 4, 400, 250, 0});
        r.call(0x84, {4, 7, -1});                 // SetSpmFrame
        r.call(0x65, {4, 100, 50, 100, 0});       // PulseLayer (not queued)
        r.call(0x6d, {4, 1});                     // SetLayerFlags
        r.call(0x4f, {4, 0, 420, 230, 0, 0});     // MoveLayer
        r.call(0x53, {4, 0, 50, 50, 0, 0});       // ScaleLayer
        r.call(0x55, {4, 0, 90, 0, 0});           // RotateLayer
        r.call(0x58, {4, 0, 10, 20, 0, 0});       // TurnLayer
        r.call(0x64, {4, 0, 3, 100, 0, 0});       // FadeLayer show
        r.run();
        const auto& rec = r.sc().images.at(4);
        auto* v = r.viewLayer(4);
        if (!v) return 3;
        if (rec.file != "B.img" || rec.frame != 7 || rec.x != 420 || rec.y != 230 ||
            rec.flags != 1 || rec.sprite_serial != serial) return 4;
        if (v->file != "A.img" || v->frame != 7) return 5;
        if (v->x != 420 || v->y != 230 || v->angle != 90 || v->yaw != 10 || v->pitch != 20) return 6;
        if (v->flags != 1 || v->sort_flags() != 8) return 7;
        if (v->pulse.from != 0.5 || v->pulse.to != 1.0 || v->pulse.period_ms <= 0) return 8;
        if (r.g.layer_views_.at(4).opacity.to != 1.0) return 9;
        if (r.g.layer_views_.at(4).scale_x.to != 0.5 || r.g.layer_views_.at(4).scale_y.to != 0.5) return 10;
    }
    // 3: occupied ShowSpm/ShowImage with no same-run actions leaves old sprite
    // entirely unchanged while record holds new values; later hide+show reveals old.
    {
        Rig r(true);
        r.begin();
        r.call(0x44, {4, AV("A.img"), 65, 20, 8, 0, 100, 100, 100});
        r.run();
        int serial = r.sc().images.at(4).sprite_serial;
        r.call1(0x64, {4, 0, 3, 0, 0, 0});
        r.tick(50);
        r.call1(0x44, {4, AV("B.img"), 400, 250, 0, 0, 100, 100, 100});
        auto* v = r.viewLayer(4);
        const auto& rec = r.sc().images.at(4);
        if (!v) return 11;
        if (rec.file != "B.img" || rec.x != 400 || rec.y != 250 || rec.sprite_serial != serial) return 12;
        if (v->file != "A.img" || v->x != 65 || v->y != 20 || v->flags != 8) return 13;
        // Later explicit action across frames: record back to base opacity (100%) must still apply.
        r.call1(0x64, {4, 0, 3, 100, 0, 0});
        r.tick(50);
        v = r.viewLayer(4);
        if (!v || r.g.layer_views_.at(4).opacity.at(r.g.now_) != 1.0) return 14;
        if (v->file != "A.img" || v->frame != 0 || v->x != 65 || v->y != 20) return 15;
        // Queued fade after another reuse stays on the old sprite.
        r.begin();
        r.call(0x45, {4, AV("C.img"), 9, 300, 200, 0});
        r.call(0x64, {4, 100, 3, 50, 1, 0});
        r.run();
        v = r.viewLayer(4);
        if (!v || v->file != "A.img" || v->frame != 0 || v->x != 65 || v->y != 20) return 16;
        if (r.sc().images.at(4).opacity != 0.5) return 17;
        r.tick(2000);
        if (r.g.layer_views_.at(4).opacity.at(r.g.now_) != 0.5) return 18;
    }
    // 4: empty slot shown twice in one VM run keeps the first sprite's look.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {6, AV("A.img"), 16, 65, 20, 8});
        r.call(0x45, {6, AV("B.img"), 4, 400, 250, 0});
        r.run();
        const auto& rec = r.sc().images.at(6);
        auto* v = r.viewLayer(6);
        if (!v || rec.file != "B.img" || rec.frame != 4 || rec.x != 400) return 19;
        if (v->file != "A.img" || v->frame != 16 || v->x != 65 || v->y != 20 || v->flags != 8) return 20;
    }
    // 5: normal removal frees the slot; a show after it makes a new sprite and adopts the new record.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {4, AV("A.img"), 16, 65, 20, 8});
        r.run();
        int serial = r.sc().images.at(4).sprite_serial;
        r.begin();
        r.call(0x4e, {4, 0});
        r.call(0x45, {4, AV("C.img"), 5, 10, 30, 0});
        r.run();
        const auto& rec = r.sc().images.at(4);
        auto* v = r.viewLayer(4);
        if (!v || rec.sprite_serial == serial) return 21;
        if (v->file != "C.img" || v->frame != 5 || v->x != 10 || v->y != 30) return 22;
        r.call1(0x4e, {4, 0});
        if (r.sc().images.count(4) || r.viewLayer(4)) return 23;
    }
    // 6: save/restore: JSON holds the rewritten record and no live snapshots;
    // restoring clears views and rebuilds the sprite from that record (as EXE 0x5b8b20).
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {4, AV("A.img"), 16, 65, 20, 8});
        r.run();
        r.call1(0x64, {4, 0, 3, 0, 0, 0});
        r.call1(0x45, {4, AV("B.img"), 4, 400, 250, 0});
        auto* v = r.viewLayer(4);
        if (!v || v->file != "A.img") return 24;
        Json j = Engine::layer_to_json(r.sc().images.at(4));
        if (j["File"].as_string() != "B.img" || j["Frame"].as_int() != 4 ||
            j["X"].as_int() != 400 || j["Y"].as_int() != 250) return 25;
        ImageLayer restored = Engine::layer_from_json(j);
        if (restored.live) return 31;
        restored.fade_ms = restored.move_ms = restored.turn_ms = restored.rotate_ms = restored.scale_ms = 0;
        r.g.layer_views_.clear();
        r.sc().images[4] = restored;
        r.frame();
        v = r.viewLayer(4);
        if (!v || v->file != "B.img" || v->frame != 4 || v->x != 400 || v->y != 250) return 27;
    }
    // 7: non-BALDR Majikoi keeps the old behaviour (re-show updates the visible layer).
    {
        Rig r(false);
        r.begin();
        r.call(0x45, {4, AV("A.img"), 16, 65, 20, 8});
        r.run();
        r.call1(0x45, {4, AV("B.img"), 4, 400, 250, 0});
        auto* v = r.viewLayer(4);
        if (!v || v->file != "B.img" || v->frame != 4 || v->x != 400 || v->y != 250) return 28;
        if (r.sc().images.at(4).live) return 29;
    }
    // 8: explicit actions before a later re-show in the same VM run survive
    // (A -> move/frame/fade -> B), and A -> B -> move/frame/fade -> C keeps one live snapshot.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {8, AV("A.img"), 16, 65, 20, 8});
        r.run();
        r.begin();
        r.call(0x4f, {8, 0, 111, 222, 0, 0});     // MoveLayer on A
        r.call(0x84, {8, 33, -1});                // SetSpmFrame on A
        r.call(0x64, {8, 0, 3, 60, 0, 0});        // FadeLayer 60% on A
        r.call(0x45, {8, AV("B.img"), 5, 400, 250, 0});
        r.run();
        const auto& recB = r.sc().images.at(8);
        auto* vB = r.viewLayer(8);
        if (!vB || recB.file != "B.img" || recB.frame != 5 || recB.x != 400 || recB.y != 250) return 32;
        if (!recB.live) return 33;
        if (vB->file != "A.img" || vB->frame != 33 || vB->x != 111 || vB->y != 222) return 34;
        const double op60 = 153.0 / 256.0, op70 = 179.0 / 256.0;
        if (r.g.layer_views_.at(8).opacity.to != op60) return 35;
        if (recB.live->file != "A.img" || recB.live->frame != 33 || recB.live->x != 111 || recB.live->y != 222 ||
            recB.live->opacity != op60) return 36;
        // A -> B (occupied) -> actions -> C (occupied) in one run.
        r.begin();
        r.call(0x45, {8, AV("B2.img"), 6, 420, 260, 0});
        r.call(0x4f, {8, 0, 123, 234, 0, 0});
        r.call(0x84, {8, 44, -1});
        r.call(0x64, {8, 0, 3, 70, 0, 0});
        r.call(0x45, {8, AV("C.img"), 7, 430, 270, 0});
        r.run();
        const auto& recC = r.sc().images.at(8);
        auto* vC = r.viewLayer(8);
        if (!vC || recC.file != "C.img" || recC.frame != 7 || recC.x != 430 || recC.y != 270) return 37;
        if (!recC.live || vC->file != "A.img" || vC->frame != 44 || vC->x != 123 || vC->y != 234) return 38;
        if (recC.live->opacity != op70 || r.g.layer_views_.at(8).opacity.to != op70) return 39;
        // A copied scene/record keeps its immutable snapshot when the original is changed later.
        ImageLayer copied = r.sc().images.at(8);
        r.call1(0x84, {8, 55, -1});
        auto* vAfter = r.viewLayer(8);
        if (!vAfter || vAfter->frame != 55 || !recC.live || r.sc().images.at(8).live->frame != 55) return 40;
        if (!copied.live || copied.live->frame != 44 || copied.frame != 7) return 41;
    }
    // 9: removal after an occupied reuse frees the snapshot; the next show is a fresh sprite.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {9, AV("A.img"), 16, 65, 20, 8});
        r.run();
        r.call1(0x45, {9, AV("B.img"), 4, 400, 250, 0});
        if (!r.sc().images.at(9).live) return 42;
        r.begin();
        r.call(0x4e, {9, 0});
        r.call(0x45, {9, AV("C.img"), 5, 10, 30, 0});
        r.run();
        const auto& rec = r.sc().images.at(9);
        auto* v = r.viewLayer(9);
        if (!v || rec.file != "C.img" || v->file != "C.img" || v->frame != 5 || v->x != 10 || v->y != 30) return 43;
        if (rec.live) return 44;
    }
    // 10: 0x08c/0x08d layer width/height read the live sprite (EXE 0x626a60 / 0x626ab0
    // dereference the sprite at 0x9c9500 + layer*12, never the record); after restore they
    // read the rebuilt record's new image.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {10, AV("A.img"), 16, 65, 20, 8});
        r.run();
        r.call1(0x8c, {10});
        if (r.vm.r_[0] != 100) return 45;
        r.call1(0x8d, {10});
        if (r.vm.r_[0] != 50) return 46;
        r.call1(0x45, {10, AV("B.img"), 4, 400, 250, 0});
        if (r.sc().images.at(10).file != "B.img" || !r.sc().images.at(10).live) return 47;
        r.call1(0x8c, {10});
        if (r.vm.r_[0] != 100) return 48;
        r.call1(0x8d, {10});
        if (r.vm.r_[0] != 50) return 49;
        r.call1(0x8c, {31});
        if (r.vm.r_[0] != 0) return 50;
        Json j = Engine::layer_to_json(r.sc().images.at(10));
        ImageLayer restored = Engine::layer_from_json(j);
        restored.fade_ms = restored.move_ms = restored.turn_ms = restored.rotate_ms = restored.scale_ms = 0;
        r.g.layer_views_.clear();
        r.sc().images[10] = restored;
        r.frame();
        r.call1(0x8c, {10});
        if (r.vm.r_[0] != 400) return 51;
        r.call1(0x8d, {10});
        if (r.vm.r_[0] != 300) return 52;
    }
    // 11: queued MoveLayer/PulseLayer after an occupied ShowSpm update the live sprite's
    // snapshot and record without moving the old picture to the new record early.
    {
        Rig r(true);
        r.begin();
        r.call(0x45, {11, AV("A.img"), 16, 65, 20, 8});
        r.run();
        r.begin();
        r.call(0x45, {11, AV("B.img"), 4, 400, 250, 0});
        r.call(0x4f, {11, 100, 150, 250, 1, 0});   // queued MoveLayer
        r.call(0x65, {11, 100, 60, 80, 1});        // queued PulseLayer
        r.run();
        const auto& rec = r.sc().images.at(11);
        auto* v = r.viewLayer(11);
        if (!v || !rec.live || rec.file != "B.img" || rec.x != 150 || rec.y != 250) return 53;
        if (v->file != "A.img" || v->frame != 16) return 54;
        if (rec.live->x != 150 || rec.live->y != 250 || rec.live->pulse.from != 0.6 || rec.live->pulse.to != 0.8)
            return 55;
        if (r.g.layer_views_.at(11).x.at(r.g.now_) != 65 || r.g.layer_views_.at(11).y.at(r.g.now_) != 20)
            return 56;
        if (r.g.layer_views_.at(11).opacity.at(r.g.now_) != 1.0) return 57;
        r.tick(2000);
        if (r.g.layer_views_.at(11).x.at(r.g.now_) != 150 || r.g.layer_views_.at(11).y.at(r.g.now_) != 250)
            return 58;
        if (r.g.layer_views_.at(11).layer.file != "A.img" || r.g.layer_views_.at(11).layer.frame != 16)
            return 59;
        if (r.g.layer_views_.at(11).layer.pulse.from != 0.6 || r.g.layer_views_.at(11).layer.pulse.to != 0.8)
            return 60;
    }
    return 0;
}
