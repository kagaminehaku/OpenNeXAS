#include "nexas_api.h"
#include "engine.h"
#include "game.h"
#include "image_ops.h"
#include "pac_archive.h"
#include "grp_image.h"
#include "script.h"
#include <algorithm>
#include <functional>
#include <string>
#include <cstring>
#include <vector>

static thread_local std::string g_last_error;

static void set_error(const std::string& msg) {
    g_last_error = msg;
}

struct NexasEngine {
    nexas::Engine engine;
    std::string result; // last nexas_engine_call result
};

struct NexasGame {
    nexas::Game game;
    std::string result; // last JSON result handed out
};

struct NexasPacArchive {
    std::unique_ptr<nexas::PacArchive> arc;
};

struct NexasGrpImage {
    nexas::GrpImage* img;
};

struct NexasScript {
    std::unique_ptr<nexas::Script> scr;
};

extern "C" {

NEXAS_API NexasPacArchive* nexas_pac_open(const char* path) {
    try {
        auto arc = nexas::PacArchive::open(path);
        if (!arc) {
            set_error("Failed to open PAC archive");
            return nullptr;
        }
        auto handle = new NexasPacArchive();
        handle->arc = std::move(arc);
        return handle;
    } catch (const std::exception& e) {
        set_error(e.what());
        return nullptr;
    }
}

NEXAS_API void nexas_pac_close(NexasPacArchive* arc) {
    delete arc;
}

NEXAS_API int32_t nexas_pac_entry_count(const NexasPacArchive* arc) {
    if (!arc || !arc->arc) return 0;
    return (int32_t)arc->arc->entries().size();
}

NEXAS_API int32_t nexas_pac_compression_type(const NexasPacArchive* arc) {
    if (!arc || !arc->arc) return 0;
    return (int32_t)arc->arc->compression();
}

NEXAS_API int32_t nexas_pac_entry_info(
    const NexasPacArchive* arc,
    int32_t index,
    const char** out_name,
    uint32_t* out_offset,
    uint32_t* out_unpacked_size,
    uint32_t* out_size,
    int32_t* out_is_packed)
{
    if (!arc || !arc->arc) return -1;
    auto& entries = arc->arc->entries();
    if (index < 0 || index >= (int32_t)entries.size()) return -1;

    auto& e = entries[index];
    if (out_name) *out_name = e.name.c_str();
    if (out_offset) *out_offset = e.offset;
    if (out_unpacked_size) *out_unpacked_size = e.unpacked_size;
    if (out_size) *out_size = e.size;
    if (out_is_packed) *out_is_packed = e.is_packed ? 1 : 0;
    return 0;
}

NEXAS_API int32_t nexas_pac_read_entry(
    const NexasPacArchive* arc,
    int32_t index,
    uint8_t** out_data,
    uint32_t* out_size)
{
    if (!arc || !arc->arc || !out_data || !out_size) return -1;
    auto& entries = arc->arc->entries();
    if (index < 0 || index >= (int32_t)entries.size()) return -1;

    try {
        auto data = arc->arc->read_entry(entries[index]);
        if (data.empty()) {
            set_error("Failed to read entry");
            return -1;
        }
        *out_size = (uint32_t)data.size();
        *out_data = new uint8_t[data.size()];
        std::memcpy(*out_data, data.data(), data.size());
        return 0;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

NEXAS_API void nexas_free(void* ptr) {
    delete[] static_cast<uint8_t*>(ptr);
}

NEXAS_API NexasGrpImage* nexas_grp_decode(const uint8_t* data, uint32_t size) {
    try {
        auto img = nexas::grp_decode(data, size);
        if (!img) {
            set_error("Failed to decode GRP image");
            return nullptr;
        }
        auto handle = new NexasGrpImage();
        handle->img = img;
        return handle;
    } catch (const std::exception& e) {
        set_error(e.what());
        return nullptr;
    }
}

NEXAS_API void nexas_grp_close(NexasGrpImage* img) {
    if (img) {
        nexas::grp_free(img->img);
        delete img;
    }
}

NEXAS_API int32_t nexas_grp_width(const NexasGrpImage* img) {
    return img && img->img ? (int32_t)img->img->width : 0;
}

NEXAS_API int32_t nexas_grp_height(const NexasGrpImage* img) {
    return img && img->img ? (int32_t)img->img->height : 0;
}

NEXAS_API int32_t nexas_grp_bpp(const NexasGrpImage* img) {
    return img && img->img ? img->img->bpp : 0;
}

NEXAS_API int32_t nexas_grp_get_bgra(
    const NexasGrpImage* img,
    uint8_t** out_data,
    uint32_t* out_size)
{
    if (!img || !img->img || !out_data || !out_size) return -1;
    try {
        auto bgra = nexas::grp_to_bgra(*img->img);
        if (bgra.empty()) {
            set_error("Failed to convert GRP to BGRA");
            return -1;
        }
        *out_size = (uint32_t)bgra.size();
        *out_data = new uint8_t[bgra.size()];
        std::memcpy(*out_data, bgra.data(), bgra.size());
        return 0;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

// --- Script ---

NEXAS_API NexasScript* nexas_script_parse(const uint8_t* data, uint32_t size) {
    try {
        auto scr = nexas::Script::parse(data, size);
        if (!scr) {
            set_error("Failed to parse script");
            return nullptr;
        }
        auto handle = new NexasScript();
        handle->scr = std::move(scr);
        return handle;
    } catch (const std::exception& e) {
        set_error(e.what());
        return nullptr;
    }
}

NEXAS_API void nexas_script_close(NexasScript* scr) {
    delete scr;
}

NEXAS_API int32_t nexas_script_code_count(const NexasScript* scr) {
    return scr && scr->scr ? (int32_t)scr->scr->codes().size() : 0;
}

NEXAS_API int32_t nexas_script_string_count(const NexasScript* scr) {
    return scr && scr->scr ? (int32_t)scr->scr->strings().size() : 0;
}

NEXAS_API int32_t nexas_script_dialogue_count(const NexasScript* scr) {
    return scr && scr->scr ? (int32_t)scr->scr->dialogues().size() : 0;
}

NEXAS_API const char* nexas_script_get_string(const NexasScript* scr, int32_t index) {
    if (!scr || !scr->scr) return "";
    return scr->scr->get_string((uint32_t)index).c_str();
}

NEXAS_API int32_t nexas_script_get_dialogue(
    const NexasScript* scr, int32_t index,
    const char** out_speaker, const char** out_message)
{
    if (!scr || !scr->scr) return -1;
    auto& dlgs = scr->scr->dialogues();
    if (index < 0 || index >= (int32_t)dlgs.size()) return -1;
    if (out_speaker) *out_speaker = dlgs[index].speaker.c_str();
    if (out_message) *out_message = dlgs[index].message.c_str();
    return 0;
}

NEXAS_API int32_t nexas_script_get_code(
    const NexasScript* scr, int32_t index,
    uint32_t* out_opcode, uint32_t* out_operand)
{
    if (!scr || !scr->scr) return -1;
    auto& codes = scr->scr->codes();
    if (index < 0 || index >= (int32_t)codes.size()) return -1;
    if (out_opcode) *out_opcode = codes[index].opcode;
    if (out_operand) *out_operand = codes[index].operand;
    return 0;
}

NEXAS_API int32_t nexas_script_codes(const NexasScript* scr, const uint32_t** out_codes) {
    if (!scr || !scr->scr || !out_codes) return 0;
    static_assert(sizeof(nexas::ScriptCode) == 8, "ScriptCode must be two packed u32");
    auto& codes = scr->scr->codes();
    *out_codes = codes.empty() ? nullptr : reinterpret_cast<const uint32_t*>(codes.data());
    return (int32_t)codes.size();
}

// --- Engine ---

static uint8_t* copy_out(const std::vector<uint8_t>& data, uint8_t** out_data, uint32_t* out_size) {
    *out_size = static_cast<uint32_t>(data.size());
    *out_data = new uint8_t[data.empty() ? 1 : data.size()];
    if (!data.empty()) std::memcpy(*out_data, data.data(), data.size());
    return *out_data;
}

NEXAS_API NexasEngine* nexas_engine_create(void) {
    try {
        return new NexasEngine();
    } catch (const std::exception& e) {
        set_error(e.what());
        return nullptr;
    }
}

NEXAS_API void nexas_engine_destroy(NexasEngine* engine) {
    delete engine;
}

NEXAS_API const char* nexas_engine_call(NexasEngine* engine, const char* request_json) {
    if (!engine || !request_json) return "null";
    try {
        bool ok = false;
        nexas::Json request = nexas::Json::parse(request_json, &ok);
        if (!ok) {
            engine->result = "{\"Error\":\"bad request JSON\"}";
        } else {
            engine->result = engine->engine.call(request).dump();
        }
    } catch (const std::exception& e) {
        nexas::Json err = nexas::Json::object();
        err["Error"] = std::string(e.what());
        engine->result = err.dump();
    }
    return engine->result.c_str();
}

NEXAS_API int32_t nexas_engine_read_file(NexasEngine* engine, const char* archive, const char* name,
                                         uint8_t** out_data, uint32_t* out_size) {
    if (!engine || !archive || !name || !out_data || !out_size) return -1;
    try {
        auto data = engine->engine.read_file(archive, name);
        if (!data) {
            set_error(std::string("not found: ") + archive + "/" + name);
            return -1;
        }
        copy_out(*data, out_data, out_size);
        return 0;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

NEXAS_API int32_t nexas_engine_rule_mask(NexasEngine* engine, int32_t rule, uint8_t** out_data, uint32_t* out_size) {
    if (!engine || !out_data || !out_size) return -1;
    const auto& mask = engine->engine.rule_mask(rule);
    if (mask.empty()) return -1;
    copy_out(mask, out_data, out_size);
    return 0;
}

NEXAS_API int32_t nexas_image_decode(const uint8_t* data, uint32_t size, int32_t black_is_transparent,
                                     uint8_t** out_bgra, int32_t* out_width, int32_t* out_height) {
    if (!data || !out_bgra || !out_width || !out_height) return -1;
    try {
        // Pre-decoded premultiplied BGRA frame from virtual @nmv archive ("NBGR" + u32 w + u32 h + pixels).
        if (size >= 12 && std::memcmp(data, "NBGR", 4) == 0) {
            uint32_t w = 0, h = 0;
            std::memcpy(&w, data + 4, 4);
            std::memcpy(&h, data + 8, 4);
            size_t bytes = static_cast<size_t>(w) * h * 4;
            if (w > 0 && h > 0 && size == 12 + bytes) {
                *out_bgra = new uint8_t[bytes];
                std::memcpy(*out_bgra, data + 12, bytes);
                *out_width = static_cast<int32_t>(w);
                *out_height = static_cast<int32_t>(h);
                return 0;
            }
            return -1;
        }
        int w = 0, h = 0;
        std::vector<uint8_t> pixels;
        if (black_is_transparent) pixels = nexas::decode_keyed_bmp(data, size, w, h);
        if (pixels.empty()) {
            static const uint8_t png[4] = {0x89, 'P', 'N', 'G'};
            if (size >= 4 && (std::memcmp(data, png, 4) == 0 || (data[0] == 'B' && data[1] == 'M'))) return -1;
            nexas::GrpImage* grp = nexas::grp_decode(data, size);
            if (!grp) return -1;
            w = static_cast<int>(grp->width);
            h = static_cast<int>(grp->height);
            pixels = nexas::grp_to_bgra(*grp);
            nexas::grp_free(grp);
            if (pixels.size() < static_cast<size_t>(w) * h * 4) return -1;
        }
        uint32_t ignored = 0;
        copy_out(pixels, out_bgra, &ignored);
        *out_width = w;
        *out_height = h;
        return 0;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

NEXAS_API void nexas_image_apply_mask(uint8_t* bgra, int32_t width, int32_t height, int32_t stride,
                                      const uint8_t* mask, uint32_t mask_size) {
    nexas::apply_mask(bgra, width, height, stride, mask, mask_size);
}

NEXAS_API void nexas_image_apply_effect(uint8_t* bgra, int32_t width, int32_t height, int32_t stride,
                                        int32_t flags, int32_t v1, int32_t v2, int32_t v3) {
    nexas::apply_effect(bgra, width, height, stride, nexas::ImageEffect{flags, v1, v2, v3});
}

// --- Game (the player: VM pacing, animation, screens, input; the frontend only draws) ---

static const char* json_result(NexasGame* g, const std::function<nexas::Json()>& make) {
    if (!g) return "null";
    try {
        g->result = make().dump();
    } catch (const std::exception& e) {
        nexas::Json err = nexas::Json::object();
        err["Error"] = std::string(e.what());
        g->result = err.dump();
    }
    return g->result.c_str();
}

NEXAS_API char* nexas_game_parts(const char* game_dir) {
    if (!game_dir) return nullptr;
    try {
        nexas::Json arr = nexas::Json::array();
        for (const auto& p : nexas::GameProfile::list_parts(game_dir)) {
            nexas::Json item = nexas::Json::object();
            item["Id"] = p.id;
            item["Title"] = p.title;
            item["Exe"] = p.exe;
            item["SystemArchive"] = p.system_archive;
            item["Generation"] = nexas::generation_name(p.generation);
            item["Playable"] = p.playable;
            arr.push_back(std::move(item));
        }
        std::string s = arr.dump();
        char* out = reinterpret_cast<char*>(new uint8_t[s.size() + 1]);
        std::memcpy(out, s.c_str(), s.size() + 1);
        return out;
    } catch (const std::exception& e) {
        set_error(e.what());
        return nullptr;
    }
}

NEXAS_API NexasGame* nexas_game_create(void) {
    try {
        return new NexasGame();
    } catch (const std::exception& e) {
        set_error(e.what());
        return nullptr;
    }
}

NEXAS_API void nexas_game_destroy(NexasGame* game) { delete game; }

NEXAS_API int32_t nexas_game_open_part(NexasGame* g, const char* game_dir, const char* part, const char* save_dir,
                                       const char* settings_path) {
    if (!g || !game_dir || !save_dir || !settings_path) return -1;
    try {
        if (g->game.open(game_dir, save_dir, settings_path, part ? part : "")) return 0;
        set_error(g->game.open_error());
        return -1;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

NEXAS_API int32_t nexas_game_open(NexasGame* g, const char* game_dir, const char* save_dir, const char* settings_path) {
    return nexas_game_open_part(g, game_dir, "", save_dir, settings_path);
}

NEXAS_API void nexas_game_set_unlock_all(NexasGame* g, int32_t on) {
    if (g) g->game.set_unlock_all(on != 0);
}

NEXAS_API int32_t nexas_game_step(NexasGame* g, int32_t dt_ms) {
    if (!g) return -1;
    try {
        g->game.step(dt_ms);
        return 0;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

NEXAS_API int32_t nexas_game_audio_read(NexasGame* g, float* out, int32_t count) {
    if (!out || count <= 0) return 0;
    if (!g) {
        std::fill(out, out + count, 0.0f);
        return count;
    }
    try {
        return g->game.read_audio(out, count);
    } catch (...) { // the audio thread: no error state of its own
        std::fill(out, out + count, 0.0f);
        return count;
    }
}

NEXAS_API void nexas_game_pointer(NexasGame* g, int32_t type, float x, float y, int32_t button) {
    if (!g) return;
    try {
        g->game.pointer(type, x, y, button);
    } catch (const std::exception& e) {
        set_error(e.what());
    }
}

NEXAS_API void nexas_game_wheel(NexasGame* g, float dy) {
    if (!g) return;
    try {
        g->game.wheel(dy);
    } catch (const std::exception& e) {
        set_error(e.what());
    }
}

NEXAS_API void nexas_game_key(NexasGame* g, const char* name, int32_t down) {
    if (!g || !name) return;
    try {
        g->game.key(name, down != 0);
    } catch (const std::exception& e) {
        set_error(e.what());
    }
}

NEXAS_API int32_t nexas_game_draw(NexasGame* g, const NexasDrawItem** items, const char** strings, int32_t* strings_size) {
    if (!g || !items || !strings || !strings_size) return 0;
    static_assert(sizeof(NexasDrawItem) == sizeof(nexas::DrawItem), "NexasDrawItem must match nexas::DrawItem");
    try {
        const nexas::DrawList& list = g->game.draw();
        *items = reinterpret_cast<const NexasDrawItem*>(list.items.data());
        *strings = list.strings.data();
        *strings_size = static_cast<int32_t>(list.strings.size());
        return static_cast<int32_t>(list.items.size());
    } catch (const std::exception& e) {
        set_error(e.what());
        return 0;
    }
}

NEXAS_API const char* nexas_game_events(NexasGame* g) {
    return json_result(g, [&] { return g->game.take_events(); });
}

NEXAS_API const char* nexas_game_texture(NexasGame* g, int32_t id) {
    return json_result(g, [&] { return g->game.texture_info(id); });
}

NEXAS_API const char* nexas_game_call(NexasGame* g, const char* request_json) {
    return json_result(g, [&] {
        bool ok = false;
        nexas::Json request = nexas::Json::parse(request_json ? request_json : "", &ok);
        if (!ok) {
            nexas::Json err = nexas::Json::object();
            err["Error"] = "bad request JSON";
            return err;
        }
        return g->game.call(request);
    });
}

NEXAS_API int32_t nexas_game_read_file(NexasGame* g, const char* archive, const char* name, uint8_t** out_data,
                                       uint32_t* out_size) {
    if (!g || !archive || !name || !out_data || !out_size) return -1;
    try {
        auto data = g->game.engine().read_file(archive, name);
        if (!data) return -1;
        copy_out(*data, out_data, out_size);
        return 0;
    } catch (const std::exception& e) {
        set_error(e.what());
        return -1;
    }
}

NEXAS_API int32_t nexas_game_movie_frame(NexasGame* g, const uint8_t** bgra, int32_t* width, int32_t* height,
                                         int32_t* serial) {
    if (!g || !bgra || !width || !height || !serial) return -1;
    int w = 0, h = 0, s = 0;
    if (!g->game.movie_frame(bgra, &w, &h, &s)) return -1;
    *width = w;
    *height = h;
    *serial = s;
    return 0;
}

NEXAS_API void nexas_game_transition_blend(NexasGame* g, int32_t aux, int32_t cut, const uint8_t* src,
                                           const uint8_t* second, uint8_t* dst, int32_t pixels) {
    if (!g || !src || !dst) return;
    g->game.transition_blend(aux, cut, src, second, dst, pixels);
}

NEXAS_API const char* nexas_last_error(void) {
    return g_last_error.c_str();
}

} // extern "C"
