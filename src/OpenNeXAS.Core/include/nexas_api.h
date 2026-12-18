#pragma once

// Public C API for P/Invoke from C#

#include "nexas_export.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- PAC Archive ---

typedef struct NexasPacArchive NexasPacArchive;

NEXAS_API NexasPacArchive* nexas_pac_open(const char* path);
NEXAS_API void nexas_pac_close(NexasPacArchive* arc);

NEXAS_API int32_t nexas_pac_entry_count(const NexasPacArchive* arc);
NEXAS_API int32_t nexas_pac_compression_type(const NexasPacArchive* arc);

// Get entry info. Returns 0 on success, -1 on invalid index.
NEXAS_API int32_t nexas_pac_entry_info(
    const NexasPacArchive* arc,
    int32_t index,
    const char** out_name,
    uint32_t* out_offset,
    uint32_t* out_unpacked_size,
    uint32_t* out_size,
    int32_t* out_is_packed
);

// Read and decompress an entry. Caller must free the buffer with nexas_free().
NEXAS_API int32_t nexas_pac_read_entry(
    const NexasPacArchive* arc,
    int32_t index,
    uint8_t** out_data,
    uint32_t* out_size
);

NEXAS_API void nexas_free(void* ptr);

// --- GRP Image ---

typedef struct NexasGrpImage NexasGrpImage;

NEXAS_API NexasGrpImage* nexas_grp_decode(const uint8_t* data, uint32_t size);
NEXAS_API void nexas_grp_close(NexasGrpImage* img);

NEXAS_API int32_t nexas_grp_width(const NexasGrpImage* img);
NEXAS_API int32_t nexas_grp_height(const NexasGrpImage* img);
NEXAS_API int32_t nexas_grp_bpp(const NexasGrpImage* img);

// Get 32-bit BGRA pixel data for display. Caller must free with nexas_free().
NEXAS_API int32_t nexas_grp_get_bgra(
    const NexasGrpImage* img,
    uint8_t** out_data,
    uint32_t* out_size
);

// --- Script ---

typedef struct NexasScript NexasScript;

NEXAS_API NexasScript* nexas_script_parse(const uint8_t* data, uint32_t size);
NEXAS_API void nexas_script_close(NexasScript* scr);

NEXAS_API int32_t nexas_script_code_count(const NexasScript* scr);
NEXAS_API int32_t nexas_script_string_count(const NexasScript* scr);
NEXAS_API int32_t nexas_script_dialogue_count(const NexasScript* scr);

NEXAS_API const char* nexas_script_get_string(const NexasScript* scr, int32_t index);

// Get dialogue info. Returns 0 on success.
NEXAS_API int32_t nexas_script_get_dialogue(
    const NexasScript* scr,
    int32_t index,
    const char** out_speaker,
    const char** out_message
);

// Get code at index. Returns 0 on success.
NEXAS_API int32_t nexas_script_get_code(
    const NexasScript* scr,
    int32_t index,
    uint32_t* out_opcode,
    uint32_t* out_operand
);

// All codes as a contiguous {opcode, operand} u32 array owned by the script.
// Returns the number of codes; *out_codes stays valid until nexas_script_close.
NEXAS_API int32_t nexas_script_codes(const NexasScript* scr, const uint32_t** out_codes);

// --- Engine (script VM, scene, asset resolution, saves) ---
//
// The UI drives the engine with JSON requests {"Op": "...", ...}; see engine_call.cpp for the
// operations. Strings are UTF-8 (game file names are converted from Shift-JIS).

typedef struct NexasEngine NexasEngine;

NEXAS_API NexasEngine* nexas_engine_create(void);
NEXAS_API void nexas_engine_destroy(NexasEngine* engine);

// Returns the JSON result; the string is owned by the engine and valid until the next call.
NEXAS_API const char* nexas_engine_call(NexasEngine* engine, const char* request_json);

// A file from one of the game's archives (archive = .pac name without extension).
// Caller frees the buffer with nexas_free(). Returns 0 on success.
NEXAS_API int32_t nexas_engine_read_file(NexasEngine* engine, const char* archive, const char* name,
                                         uint8_t** out_data, uint32_t* out_size);

// RuleNN.fil transition mask: one threshold byte per screen pixel (800x600).
// Caller frees the buffer with nexas_free(). Returns 0 on success, -1 when there is no such rule.
NEXAS_API int32_t nexas_engine_rule_mask(NexasEngine* engine, int32_t rule, uint8_t** out_data, uint32_t* out_size);

// --- Images ---

// Decodes GRP images and, when black_is_transparent is set, 24-bit BMP background patches
// (pure black = transparent) to premultiplied BGRA, top row first. PNG and plain BMP are left to
// the UI toolkit (returns -1). Caller frees the buffer with nexas_free(). Returns 0 on success.
NEXAS_API int32_t nexas_image_decode(const uint8_t* data, uint32_t size, int32_t black_is_transparent,
                                     uint8_t** out_bgra, int32_t* out_width, int32_t* out_height);

// Applies a raw .fil or grayscale BMP alpha mask in place to premultiplied BGRA pixels.
NEXAS_API void nexas_image_apply_mask(uint8_t* bgra, int32_t width, int32_t height, int32_t stride,
                                      const uint8_t* mask, uint32_t mask_size);

// Applies an image effect (flags, v1..v3 as in the scene's Effect objects) in place to
// premultiplied BGRA pixels.
NEXAS_API void nexas_image_apply_effect(uint8_t* bgra, int32_t width, int32_t height, int32_t stride,
                                        int32_t flags, int32_t v1, int32_t v2, int32_t v3);

// --- Game: the player ---
//
// The game drives the VM in real time, animates the scene, lays out the message window, bars,
// choices, backlog and the engine's own screens (save/load, config, extras), and handles input.
// Each frame the frontend calls step, then draw, then events; it draws the items, carries out the
// requests, and forwards pointer / wheel / key input (coordinates in the 800x600 game screen,
// key names as in Avalonia's Key enum: "Space", "Return", "F5", "LeftCtrl", …).

typedef struct NexasGame NexasGame;

// One thing to draw (see draw.h for the fields): kind 0 sprite (texture id, source → destination),
// 1 fill, 2 text run (UTF-8 at strings[texture], length bytes; sx = char width, sy = char height),
// 3/4 group begin/end (a picture drawn as one layer: texture = group id, aux = rule, aux2 = cut).
typedef struct NexasDrawItem {
    int32_t kind, texture, length, flags;
    float sx, sy, sw, sh;
    float x, y, w, h;
    float opacity, angle, ox, oy;
    uint32_t color, color2, color3;
    float outline;
    float clip_x, clip_y, clip_w, clip_h;
    int32_t aux, aux2;
    float quad[8]; // kind 5 (sprite on a quad): the source rect's corners, TL TR BR BL
} NexasDrawItem;

// Lists the game parts of a folder as a UTF-8 JSON array:
// [{"Id", "Title", "Exe", "SystemArchive", "Generation", "Playable"}, ...].
// Single-game folders have one entry with SystemArchive == ""; non-NeXAS folders return "[]".
// Caller frees the returned string with nexas_free().
NEXAS_API char* nexas_game_parts(const char* game_dir);

NEXAS_API NexasGame* nexas_game_create(void);
NEXAS_API void nexas_game_destroy(NexasGame* game);
// Opens the game folder (or a specific part of a multi-game folder) and starts its boot script. Returns 0 on success.
NEXAS_API int32_t nexas_game_open(NexasGame* game, const char* game_dir, const char* save_dir, const char* settings_path);
NEXAS_API int32_t nexas_game_open_part(NexasGame* game, const char* game_dir, const char* part, const char* save_dir, const char* settings_path);
// Enables/disables the non-destructive "Unlock All" overlay (call before nexas_game_open).
NEXAS_API void nexas_game_set_unlock_all(NexasGame* game, int32_t on);
// 0, or -1 when the step threw (the message in nexas_last_error).
NEXAS_API int32_t nexas_game_step(NexasGame* game, int32_t dt_ms);
// The game's sound, decoded and mixed by the core: fills `count` floats of interleaved 44.1 kHz
// stereo and returns count. Called from the frontend's audio thread; the game must outlive it.
NEXAS_API int32_t nexas_game_audio_read(NexasGame* game, float* out, int32_t count);
// type 0 move, 1 press, 2 release; button 0 left, 1 right, 2 middle.
NEXAS_API void nexas_game_pointer(NexasGame* game, int32_t type, float x, float y, int32_t button);
NEXAS_API void nexas_game_wheel(NexasGame* game, float dy);
NEXAS_API void nexas_game_key(NexasGame* game, const char* name, int32_t down);
// The frame's draw items; valid until the next call into the game.
NEXAS_API int32_t nexas_game_draw(NexasGame* game, const NexasDrawItem** items, const char** strings, int32_t* strings_size);
// Requests since the last call (JSON array): fullscreen, cursor, quit, thumbnail {Path}, screenshot {Dir}.
NEXAS_API const char* nexas_game_events(NexasGame* game);
// A texture id → {Archive, File, Keyed, Effect} or {Path, Keyed, Effect}.
NEXAS_API const char* nexas_game_texture(NexasGame* game, int32_t id);
// The movie's picture for the texture {"Movie": true}: BGRA, width * 4 bytes a row, valid until the
// next call into the game; serial changes with the picture. Returns 0 while a movie shows.
NEXAS_API int32_t nexas_game_movie_frame(NexasGame* game, const uint8_t** bgra, int32_t* width, int32_t* height,
                                         int32_t* serial);
// Menu commands ({"Op": "StartScript" | "ToggleAuto" | "ToggleSkip" | "Backlog" | "SaveSlot" |
// "LoadSlot" | "SkipUnread" | "State" | …}); other operations go to the engine (engine_call.cpp).
NEXAS_API const char* nexas_game_call(NexasGame* game, const char* request_json);
NEXAS_API int32_t nexas_game_read_file(NexasGame* game, const char* archive, const char* name,
                                       uint8_t** out_data, uint32_t* out_size);
// One frame of a transition (a draw group's aux / aux2): BGRA src (and `second`, the group named by
// the group's length, or null) → opaque dst, computed as the exe draws it (Game::transition_blend).
NEXAS_API void nexas_game_transition_blend(NexasGame* game, int32_t aux, int32_t cut, const uint8_t* src,
                                           const uint8_t* second, uint8_t* dst, int32_t pixels);

// --- Utility ---

NEXAS_API const char* nexas_last_error(void);

#ifdef __cplusplus
}
#endif
