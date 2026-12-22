"""Spoiler-free BALDR SKY @iNN message-tag regression checks (fresh temporary saves)."""
import argparse
import collections
import ctypes as ct
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

from baldr_save_tabs import DrawItem, Lib as BaseLib


HELPER_SOURCE = r'''
#include "scene.h"
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <vector>
#include <cstdio>
using namespace nexas;

static bool vec_is(const std::vector<int>& v, const std::vector<int>& w) { return v == w; }
static bool text_is(const std::u32string& s, const char* a) {
    std::u32string w;
    for (; *a; ++a) w.push_back(static_cast<unsigned char>(*a));
    return s == w;
}

int main(int argc, char** argv) {
    int failures = 0;
    auto check = [&](bool ok, const char* label) {
        if (!ok) { ++failures; std::printf("FAIL %s\n", label); }
    };
    std::map<int, int> vars{{2, 25}, {1, 0}, {6, 0}};

    // BALDR: @i selects a palette colour index and emits no characters, even with nonzero sysvars.
    MessageText::set_dialect(MessageText::Dialect::Baldr);
    check(MessageText::exe_codes(), "baldr exe_codes");
    MessageText b = MessageText::parse("A@i02B", &vars);
    check(text_is(b.text, "AB"), "baldr no digits");
    check(b.color_override == 2, "baldr color_override");
    check(vec_is(b.color_overrides, {-1, 2}), "baldr color_overrides");
    MessageText b2 = MessageText::parse("@i01A@i02B", &vars);
    check(text_is(b2.text, "AB"), "baldr two segments text");
    check(vec_is(b2.color_overrides, {1, 2}), "baldr two segments colours");
    MessageText b3 = b2.append("C");
    check(text_is(b3.text, "ABC") && vec_is(b3.color_overrides, {1, 2, 2}), "baldr append carries colour");
    MessageText b4 = b2.append("@i06C");
    check(text_is(b4.text, "ABC") && vec_is(b4.color_overrides, {1, 2, 6}), "baldr append changes colour");
    MessageText b5 = MessageText::parse("B", &vars);
    check(b5.color_override == -1 && b5.color_overrides.empty(), "baldr fresh parse resets colour");
    MessageText b6 = MessageText::parse(b.source, &vars);
    check(vec_is(b6.color_overrides, b.color_overrides) && b6.color_override == b.color_override,
          "baldr reparse from saved source keeps colour");

    // Majikoi and MajikoiS keep variable interpolation.
    for (auto d : {MessageText::Dialect::Majikoi, MessageText::Dialect::MajikoiS}) {
        MessageText::set_dialect(d);
        MessageText m = MessageText::parse("A@i02B", &vars);
        check(text_is(m.text, "A25B") && m.color_overrides.empty() && m.color_override == -1,
              "majikoi-family interpolation unchanged");
    }

    // Aozora and Parfait keep their legacy colour-group behaviour.
    for (auto d : {MessageText::Dialect::Aozora, MessageText::Dialect::Parfait}) {
        MessageText::set_dialect(d);
        check(!MessageText::exe_codes(), "legacy exe_codes");
        MessageText l = MessageText::parse("A@i02B", &vars);
        check(text_is(l.text, "AB") && l.color_override == 2 && vec_is(l.color_overrides, {-1, 2}),
              "legacy colour unchanged");
    }

    // Optional saved-source check: parse a source produced by the live engine (stdin only).
    if (argc == 2 && std::string(argv[1]) == "source") {
        std::string source((std::istreambuf_iterator<char>(std::cin)), std::istreambuf_iterator<char>());
        MessageText::set_dialect(MessageText::Dialect::Baldr);
        MessageText parsed = MessageText::parse(source, &vars);
        bool saw1 = false, saw2 = false;
        for (int v : parsed.color_overrides) {
            if (v == 1) saw1 = true;
            if (v == 2) saw2 = true;
        }
        if (parsed.color_overrides.size() != parsed.text.size() || parsed.color_override != 2 ||
            !saw1 || !saw2) {
            std::printf("FAIL saved source colour reconstruction\n");
            return 1;
        }
    }
    if (!failures) std::printf("PASS message tag synthetic checks\n");
    return failures ? 1 : 0;
}
'''


def build_helper(build, include_dir, work):
    src = work / "tags_helper.cpp"
    exe = work / "tags_helper"
    src.write_text(HELPER_SOURCE)
    cmd = [
        "c++", "-std=c++17", "-I", str(include_dir), str(src),
        "-L", str(build), "-lnexas_core", f"-Wl,-rpath,{build}", "-o", str(exe),
    ]
    p = subprocess.run(cmd, capture_output=True, text=True)
    if p.returncode != 0:
        raise SystemExit("message tag helper compile failed")
    return exe


def check_real(game, build):
    lib = ct.CDLL(str(build / "libnexas_core.dylib"))
    lib.nexas_engine_create.restype = ct.c_void_p
    lib.nexas_engine_call.argtypes = [ct.c_void_p, ct.c_char_p]
    lib.nexas_engine_call.restype = ct.c_char_p
    lib.nexas_engine_destroy.argtypes = [ct.c_void_p]

    rows = subprocess.check_output(
        [str(build / "nexas_tools"), "scenes", str(game)], text=True, stderr=subprocess.DEVNULL
    ).splitlines()
    if len(rows) <= 31:
        raise SystemExit("not enough scene entries")
    row = rows[31].split("\t")
    name, function = row[0], row[1]

    engine = lib.nexas_engine_create()

    def call(op, **kwargs):
        return json.loads(lib.nexas_engine_call(engine, json.dumps(dict(Op=op, **kwargs)).encode()))

    record = None
    saved_source = None
    try:
        # Always use a fresh disposable save directory.
        with tempfile.TemporaryDirectory() as saves:
            if not call("Open", GameDir=str(game), SaveDir=saves).get("Ok"):
                raise SystemExit("game open failed")
            if not call("Start", File=name, Function=int(function)).get("Ok"):
                raise SystemExit("scene start failed")
            for _ in range(6000):
                wait = call("Run")
                kind = wait["Kind"]
                if kind in (0, 2):
                    frame = call("Frame", Skipping=False, BgmPlaying=True)
                    message = frame.get("Message", {})
                    source = message.get("Source", "")
                    if "@i" in source:
                        ids = [int(x) for x in re.findall(r"@i(\d\d)", source)]
                        tags = collections.Counter(re.findall(r"@(.)", source))
                        capture = call("Capture", AtChoice=False)
                        sysvars = capture["Vm"].get("SysVars", {}) if isinstance(capture, dict) else {}
                        values = [sysvars.get(str(i), 0) for i in ids]
                        text = message.get("Text", "")
                        # This observed message has two @i tags plus one @n and no other text-emitting tags.
                        # @i emits nothing, so the old interpolation inserted len(decimal sysvar) stray chars.
                        old_extra = sum(len(str(v)) for v in values)
                        if len(ids) != 2 or old_extra != 2:
                            raise SystemExit("unexpected @i fixture shape")
                        if len(text) != 9:
                            raise SystemExit("BALDR @i message still emits digits")
                        saved = call("Save", Slot=1, AtChoice=False).get("Ok")
                        loaded = call("Load", Slot=1).get("Ok")
                        after = call("Frame", Skipping=False, BgmPlaying=True).get("Message", {})
                        after_text = after.get("Text", "")
                        after_capture = call("Capture", AtChoice=False)
                        after_source = (after_capture.get("Scene", {}) if isinstance(after_capture, dict) else {}).get(
                            "MessageSource", "")
                        if not (saved and loaded and after_text == text and
                                len(after_text) == 9 and after_source == source):
                            raise SystemExit("BALDR @i save/load changed message")
                        record = {
                            "source_len": len(source), "tags": dict(sorted(tags.items())), "ids": ids,
                            "sysvar_vals": values, "text_len": len(text), "old_extra": old_extra,
                            "reload_text_len": len(after_text),
                        }
                        saved_source = after_source
                        break
                    if kind == 2:
                        choices = frame.get("Choices", [])
                        if not choices:
                            break
                        call("Resume", Value=choices[0]["Value"])
                    else:
                        call("Resume")
                elif kind == 3:
                    break
                else:
                    call("Resume")
    finally:
        lib.nexas_engine_destroy(engine)
    if record is None or saved_source is None:
        raise SystemExit("@i message fixture not reached")
    return record, saved_source


def check_draw_colors(game, build):
    """Real Game-layer check: two @i spans draw red then green, before and after reload."""
    lib = BaseLib(build)
    l = lib.lib
    l.nexas_game_events.argtypes = [ct.c_void_p]
    l.nexas_game_events.restype = ct.c_char_p
    rows = subprocess.check_output(
        [str(build / "nexas_tools"), "scenes", str(game)], text=True, stderr=subprocess.DEVNULL
    ).splitlines()
    if len(rows) <= 98:
        raise SystemExit("not enough scene entries")
    row = rows[98].split("\t")
    name, function = row[0], row[1]
    # Char rows 0 and 6 have colour groups 0 and 6 (slider keys 200+4*group+R/G/B).
    settings = {
        "TextSpeed": 32, "AutoSpeed": 32, "Options": {"137": 0},
        "Sliders": {"200": 1.0, "201": 0.0, "202": 0.0,
                    "224": 0.0, "225": 1.0, "226": 0.0},
    }
    red, green = 0xFFFF0000, 0xFF00FF00
    with tempfile.TemporaryDirectory() as tmp:
        save = Path(tmp) / "saves"
        save.mkdir()
        settings_path = Path(tmp) / "settings.json"
        settings_path.write_text(json.dumps(settings), encoding="utf-8")
        g = ct.c_void_p(l.nexas_game_create())
        try:
            rc = l.nexas_game_open(
                g, str(game).encode("utf-8"), str(save).encode("utf-8"), str(settings_path).encode("utf-8")
            )
            if rc != 0 or not lib.call(g, "StartScript", File=name, Function=int(function)).get("Ok"):
                raise SystemExit("draw-colour setup failed")
            target = False
            for _ in range(20000):
                if l.nexas_game_step(g, 16) != 0:
                    raise SystemExit("draw-colour step failed")
                l.nexas_game_events(g)
                if not lib.call(g, "State").get("CanSave"):
                    continue
                cap = lib.call(g, "Capture", AtChoice=False)
                scene = cap.get("Scene", {}) if isinstance(cap, dict) else {}
                source = scene.get("MessageSource", "")
                if "@i00" in source and "@i06" in source and source.index("@i00") < source.index("@i06"):
                    target = True
                    break
                lib.click(g, 400.0, 540.0)
            if not target:
                raise SystemExit("draw-colour message not reached")

            def cols():
                for _ in range(4):
                    l.nexas_game_step(g, 16)
                    l.nexas_game_events(g)
                items, strings, size = ct.POINTER(DrawItem)(), ct.c_char_p(), ct.c_int32()
                n = l.nexas_game_draw(g, ct.byref(items), ct.byref(strings), ct.byref(size))
                out = []
                for i in range(max(0, n)):
                    it = items[i]
                    if int(it.kind) == 2:
                        c = int(it.color) & 0xffffffff
                        if c in (red, green):
                            out.append((c, round(float(it.x), 2), round(float(it.y), 2)))
                return out

            before = cols()
            red_before = sum(1 for c, _, _ in before if c == red)
            green_before = sum(1 for c, _, _ in before if c == green)
            order = [c for c, _, _ in sorted(before, key=lambda t: (t[2], t[1]))]
            ordered_red_green = (red_before > 0 and green_before > 0 and
                                 order[:red_before] == [red] * red_before and
                                 order[red_before:] == [green] * green_before)
            if not (lib.call(g, "SaveSlot", Slot=1).get("Ok") and lib.call(g, "LoadSlot", Slot=1).get("Ok")):
                raise SystemExit("draw-colour reload failed")
            after = cols()
            red_after = sum(1 for c, _, _ in after if c == red)
            green_after = sum(1 for c, _, _ in after if c == green)
            if not (ordered_red_green and red_before == red_after and green_before == green_after and
                    sorted(c for c, _, _ in before) == sorted(c for c, _, _ in after)):
                raise SystemExit("BALDR @i draw-colour check failed")
            return {"red": red_before, "green": green_before,
                    "reload_red": red_after, "reload_green": green_after}
        finally:
            l.nexas_game_destroy(g)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game", type=Path)
    parser.add_argument("--build", type=Path, default=Path(__file__).resolve().parents[1] / "build/core")
    args = parser.parse_args()
    game = args.game.resolve()
    build = args.build.resolve()
    record, saved_source = check_real(game, build)
    print("PASS live BALDR @i message: source_len={source_len} tags={tags} sysvars={sysvar_vals} "
          "text_len={text_len} (old stray digits={old_extra}) reload_text_len={reload_text_len}".format(
              **record))
    draw = check_draw_colors(game, build)
    print("PASS BALDR @i draw colours: red {red}->{reload_red}, green {green}->{reload_green}, "
          "red-then-green before/after reload".format(**draw))
    include_dir = Path(__file__).resolve().parents[1] / "src/OpenNeXAS.Core/include"
    with tempfile.TemporaryDirectory() as tmp:
        helper = build_helper(build, include_dir, Path(tmp))
        p = subprocess.run([str(helper)], capture_output=True, text=True)
        if p.returncode != 0:
            raise SystemExit("synthetic profile isolation checks failed")
        p2 = subprocess.run([str(helper), "source"], input=saved_source, capture_output=True, text=True)
        if p2.returncode != 0:
            raise SystemExit("saved-source BALDR attribute reconstruction failed")
    print("PASS synthetic profile isolation: BALDR/Majikoi/MajikoiS/Aozora/Parfait, append, reset, saved source")


if __name__ == "__main__":
    saved_fd = os.dup(2)
    null_fd = os.open(os.devnull, os.O_WRONLY)
    os.dup2(null_fd, 2)
    try:
        try:
            main()
        except SystemExit:
            raise
        except Exception:
            raise SystemExit("BALDR message tag test failed") from None
    finally:
        os.dup2(saved_fd, 2)
        os.close(saved_fd)
        os.close(null_fd)
