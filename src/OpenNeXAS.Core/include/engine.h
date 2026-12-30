#pragma once

#include "baldr_battle.h"
#include "fnt_font.h"
#include "formats.h"
#include "json.h"
#include "nmv.h"
#include "game_files.h"
#include "pac_archive.h"
#include "platinum.h"
#include "profile.h"
#include "program_text.h"
#include "scene.h"
#include "screen_size.h"
#include "script_program.h"
#include "script_vm.h"

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <vector>

namespace nexas {

namespace force {
struct NetFont;
class Fight;
}

// A file in one of the game's archives (archive = .pac name without extension).
struct AssetRef {
    std::string archive, file;
    bool valid() const { return !file.empty(); }
};

// Owns a game's archives and Config tables, runs the script VM, and turns scene state
// (table rows, file names) into asset references and screen positions for the UI.
// The UI only decodes images, draws, and plays the audio commands it is handed.

class Engine {
public:
    static inline const int& ScreenWidth = ScreenSize::width;
    static inline const int& ScreenHeight = ScreenSize::height;

    Engine();
    ~Engine();

    // game_dir: folder with the .pac files; save_dir: where saves and global data go;
    // part: optional part id or System.dat archive stem for multi-game folders ("" for single-game folders).
    bool open(const std::string& game_dir, const std::string& save_dir, const std::string& part = "");
    void close();
    bool is_open() const { return !archives_.empty(); }
    const std::string& game_dir() const { return game_dir_; }
    const std::string& save_dir() const { return save_dir_; }
    // What the folder says about the game (generation, System.dat settings); read by open().
    const GameProfile& profile() const { return profile_; }
    // The texts of the game's own program (info lines, key names): translated ones in a translated game.
    const ProgramText& program_text() const { return program_text_; }
    // A file by name from any archive, also when the archive keeps it under a folder (Table/VisualInfo.dat).
    std::optional<std::vector<uint8_t>> read_any(const std::string& name) const;

    // archive "@movie": the sound of the movie playing (a RIFF WAVE), set by the game layer.
    std::optional<std::vector<uint8_t>> read_file(const std::string& archive, const std::string& name) const;
    void set_movie_sound(const std::vector<uint8_t>* wave) { movie_sound_ = wave; }
    AssetRef find(const std::string& name, std::initializer_list<const char*> archives) const;

    // --- Script ---
    // True when the file loads and defines the function; start() checks this before resetting state.
    bool can_start(const std::string& file, int function);
    bool start(const std::string& file, int function);
    bool start(const std::string& file, int function, const std::vector<int>& args);
    VmWait run();
    void resume();
    void resume(int value);
    ScriptVm& vm() { return *vm_; }
    SceneState& scene() { return scene_; }
    bool can_fight_again() const { return fight_start_ != nullptr; }
    bool fight_again(bool own_gear = false); // the last fight, from its start; own_gear: with what the player has now
    void gear_of_fight();                    // what the player had then
    BaldrBattle* battle() const { return battle_.get(); } // null in a game without one
    std::unique_ptr<force::Fight> new_net();              // another one, for what is shown before a fight
    force::Fight* net() const { return net_.get(); }      // BALDR FORCE's fights and what else is acted on its net
    AssetRef net_file(const std::string& path) const;     // by its folder: "Bmp/Meka/akira.spr"
    std::function<int(const std::string& path, int how)> net_texture;
    bool net_played = false; // there is somebody to play them
    bool net_live = false;   // ... who watches: else what is waited for is over at once
    // Where a lost fight of BALDR FORCE is tried again: the menu before it, or the fight itself.
    void net_dives() { net_dive_ = capture(false); }
    bool can_dive_again() const { return !net_dive_.is_null(); }
    bool can_fight_net_again() const { return !net_start_.is_null(); }
    bool dive_again();
    void forget_net() { net_dive_ = net_start_ = Json(); } // another story
    bool fight_net_again();
    BaldrGear* gear() const { return gear_.get(); }       // what its player has; null as well
    struct Find { // for the window that shows what was found
        int kind = 0, row = 0; // 0 a weapon, 2 a plug-in, 3 a page of the tutorial, 4 of the help, 5 a mech, 6 coins
        bool on = false;
    };
    std::vector<Find> finds;
    std::vector<BaldrGear::Grown> grown; // by slot, after a won fight
    BaldrBattle::Record result;          // ... and the fight itself
    // BALDR SKY's other ways to play, by the kind 0x1e2 has for them.
    enum class BaldrMode { Story, Survival = 3, Training = 4, Hell = 6 };
    BaldrMode baldr_mode = BaldrMode::Story;
    void leave_baldr_mode() { baldr_mode = BaldrMode::Story, lesson = {}; }
    int survival_stage_shown = 0;   // from 1
    BaldrBattle::Record survived;   // all its stages
    bool load_gear(int slot);       // only what the player has in that save
    // What is counted over all games.
    enum class BaldrCount { Trained, Survived, HellTried, HellWon };
    int baldr_count(BaldrCount what, int row) const;
    void set_baldr_count(BaldrCount what, int row, int value);
    struct Lesson { // the training's words over the picture (0x1b6) and the frame around a part of it (0x1b8)
        int kind = -1, number = 0; // 0 a chapter's name, 2 done, 3 not done
        std::string title;
        int serial = 0;
        bool framed = false;
        int left = 0, top = 0, right = 0, bottom = 0;
    } lesson;
    std::map<int, int> first_sys_vars; // for the next script that starts
    const SceneState& scene() const { return scene_; }

    // --- Asset resolution (used by the game layer) ---
    struct Piece {
        AssetRef ref;
        int sx, sy, sw, sh;      // source rectangle in the file
        double dx, dy, dw, dh;   // destination, relative to the layer position
        ImageEffect effect;      // applied to the whole decoded file (flips included)
        AssetRef mask;           // optional .fil / -msk.bmp alpha mask
        bool keyed = false;      // 24-bit BMP with pure black transparent
        AssetRef patch;          // optional keyed BMP face patch composited into this bitmap before mask/effect
        int patch_x = 0, patch_y = 0;
        int blit = 0, alpha = 256; // the SPM part's flag (flip bits cleared) and alpha
    };
    std::vector<Piece> pieces(const ImageLayer& layer, bool raw_frame = false);
    struct BackgroundDraw {
        AssetRef image, patch;   // patch: keyed BMP (black = transparent)
        int patch_x = 0, patch_y = 0;
        ImageEffect effect;
        // Visual.dat 3 and 4: the point of the picture that is at the top left of the screen (a picture larger than the screen).
        int origin_x = 0, origin_y = 0;
        // Visual.dat 5, 6 and 7: how much of the screen's scroll (x, y) and of its zoom the picture takes part in, in percent.
        int scroll_x = 100, scroll_y = 100, zoom_part = 100;
        int spot_bits = 0; // Aozora 0x063 raw & 0x7c0000 (SpotB/SpotW/Cinema)
    };
    BackgroundDraw background(int row, const ImageEffect& effect);
    AssetRef face();
    // The face picture of a Stand.dat row, or a Face.pac file (which wins), as face() finds it.
    AssetRef face_of(int row, const std::string& file) const;
    // EXE A-1 0x4cfa20: true when an active stand in scene_.stands shares Stand.dat[scene_.face_row].col[0].
    bool face_has_matching_stand() const;
    // Parfait @h<SUFFIX> (0x427080:571-619): swap speaker's stand & face at segment time.
    void apply_stand_suffix(const std::string& suffix, int fade_ms);
    std::vector<std::pair<int, ImageLayer>> stands();
    // マジこい！: StandPos.dat's place of a slot (false when there is none).
    bool stand_place(int slot, int& x, int& y) const;
    // A .fnt file of the game by its name; null when there is none.
    const FntFont* load_font(const std::string& file) const;
    bool size_of(const AssetRef& ref, int& width, int& height);
    Json process_audio(bool skipping, bool bgm_playing);
    void reset_audio();
    // A sound's length in ms from its Ogg file (last page's granule position / rate), -1 if unknown.
    int sound_length(const AssetRef& ref) const;
    const DatTable* visual_table() const { return visual_.get(); }
    const DatTable* stand_table() const { return stand_.get(); }
    const DatTable* bgm_table() const { return bgm_.get(); }
    const DatTable* event_table() const { return event_table_.get(); }
    std::unique_ptr<DatTable> load_table(const std::string& name) const;
    // The background is an event CG: a Visual.dat row CGMode.dat lists (for the simple window).
    bool background_is_cg() const { return cg_visuals_.count(scene_.background_row) != 0; }

    // --- UI queries (JSON) ---
    // Render state plus the one-shot events since the last frame (transitions, shakes, audio).
    Json frame(bool skipping, bool bgm_playing);
    Json layer_pieces(const ImageLayer& layer);
    Json history() const;
    Json cg_entries();
    Json music_entries();
    Json event_entries(bool replay);
    Json events() const;
    Json script_names() const;
    Json button(int row);
    // The picture behind a system screen (Parfait Remake's MenuWallpaper.dat): 0 backlog, 2 save, 3 load, 4 settings.
    AssetRef menu_wallpaper(int row);
    // The tab each row of CGMode.dat / ReplayMode.dat / EventMode.dat stands on (Parfait Remake; else empty).
    std::vector<int> extras_tabs(const std::string& table) const;
    Json visual_images(int row);
    Json visual_thumbnail(int row) const;
    // A Config.pac table's int cells, row by row (CGMode.dat, MusicMode.dat, ReplayMode.dat,
    // EventMode.dat, Scene.dat, ConfigString.dat); empty when the table is missing.
    std::vector<std::vector<int>> int_table(const std::string& name) const;
    std::vector<std::string> string_column(const std::string& name) const; // the first column
    void set_system_voice_character(int character) { system_voice_character_ = character; } // Parfait Remake
    // FontColor.dat rows (name and default R / G / B in 0..16, 0x408b80) and Char.dat column 1
    // (a character's FontColor.dat index, -1 when missing).
    struct FontColorEntry {
        std::string name;
        int r = 16, g = 16, b = 16;
    };
    std::vector<FontColorEntry> font_colors() const;
    int char_color_group(int char_id) const;
    int char_voice_switch(int char_id);
    // The scripts' unlock lists (0x162 CG by Visual row, 0x164 BGM by Bgm.dat row, 0x166 回想 by
    // Scene.dat row, 0x168 events by Event.dat row): the value set, 0 when never set.
    int global_list(int list, int index);
    void set_unlock_all(bool on);
    bool unlock_all() const { return unlock_all_; }
    // Event.dat column 7: the character whose CharIcon.spm icon an event's extras item shows (-1: none).
    int event_character(int event_row) const;
    // What the extras' event panel (CEventInfo 0x45c130) shows of an Event.dat row: Name (column
    // 1), Text / Text2 (columns 2 / 3), Type (its EventType.dat row's name, with the Char.dat names
    // of columns 7-14 as （A，B）) and TypeColour (that row's R / G / B as 0xRRGGBB). Null when
    // there is no such row.
    Json event_info(int event_row) const;
    Json voice_file(const std::string& voice) const;
    bool event_seen(const std::string& file, int function);
    int hit_button(double x, double y);
    const std::vector<uint8_t>& rule_mask(int rule); // empty when there is no such rule
    // System.pac CurtainFade.bmp, the 20x20 tile CCurtainFade draws (0x55673c): BGR, top row
    // first, 20 * 20 * 3 bytes; empty when the game has none.
    const std::vector<uint8_t>& curtain_tile();
    void play_bgm(int row);
    int bgm_row() const { return bgm_row_; }
    std::string bgm_title(int row) const;

    static Json layer_to_json(const ImageLayer& l);
    static ImageLayer layer_from_json(const Json& j);
    static Json effect_to_json(const ImageEffect& e);
    static ImageEffect effect_from_json(const Json& j);
    static Json pulse_to_json(const Pulse& p);
    static Pulse pulse_from_json(const Json& j);

    // Volumes (0..1). Returns the playing BGM's new volume.
    float set_volumes(float bgm, float se, float voice);
    // Live effective volumes for every active channel (bgm, bgm2, voice, se*) after slider changes.
    std::vector<std::pair<std::string, float>> active_channel_volumes() const;
    // Parfait BGM bank offset (Parfait.exe 0x405253: DAT_00e9a6b8 == 0 -> +39 Classic bank, 1 -> +0 default).
    void set_bgm_bank_offset(int offset) { bgm_bank_offset_ = offset; }
    // SystemVoice character ID (Aozora DAT_00a86978: -1=OFF, 1..7; Parfait DAT_00e9af3c: 0=OFF, 1..6) and volume (0..1).
    void set_system_voice(int ch, float vol) { sysvoice_char_ = ch; sysvoice_volume_ = vol; }

    // --- Saves (JSON files in save_dir) ---
    Json capture(bool at_choice);
    bool restore(const Json& save);
    bool save_to(int slot, bool at_choice, const std::vector<Json>* undo_stack = nullptr);
    Json save_info(int slot) const;
    bool slot_protected(int slot) const;
    void set_slot_protected(int slot, bool on);
    bool load_from(int slot, std::vector<Json>* undo_stack = nullptr);
    bool swap_saves(int a, int b);
    bool delete_save(int slot);
    // A save's comment (the save list's text, "Summary") replaced; false when the slot is empty.
    bool set_save_comment(int slot, const std::string& text);
    void save_global();
    // Global flags (DAT_0083a5e0 / global.json "Flags"): used by Majikoi S ButtonEx.dat config radios (EXE 0x58468d).
    int global_flag(int index) const;
    void set_global_flag(int index, int value);
    void reset_button_ex_defaults();
    Json button_ex_defs();
    // Whether choice slot `slot` of the choice showing now was picked before, and recording it
    // (0x454990 / 0x4547d0: keyed by the script and its last Line operand).
    bool choice_chosen(int slot);
    void record_choice(int slot);

    // The UI's entry point (C API nexas_engine_call): {"Op": name, ...arguments} → result.
    // See engine_call.cpp for the operations.
    Json call(const Json& request);

    // Animation `id` of an SPM's animation table, or null.
    const SpmAnimation* spm_animation(const std::string& file, int id);
    // Load an .spm or .ani file by name (cached), or null.
    const SpmFile* load_spm(const std::string& name);
    AssetRef find_anywhere(const std::string& name) const; // in whatever archive has it
    // Load a Majikoi S .nmv overlay animation by name (LRU cached), or null.
    const NmvFile* load_nmv(const std::string& name) const;
    // Pixel width/height of an ImageLayer (image, SPM, .nmv, or #visual:<row>).
    // An .spm layer names an animation: the same layer with the picture that starts it in `frame`, as pieces() wants it.
    ImageLayer still(const ImageLayer& layer);
    std::pair<int, int> layer_size(const ImageLayer& layer);
    std::array<int, 4> layer_box(const ImageLayer& layer); // its picture: left, top (from the layer's place), width, height
    // Pixel alpha hit-test on an SPM/ANI piece (Aozora CButton 0x402f10: surface->vt[0x98](sx, sy) != 0).
    bool piece_opaque(const Piece& p, double lx, double ly);

private:
    void make_battle(); // src/games/baldr/game_baldr_battle.cpp
    void make_net();    // src/games/force/game_force_fight.cpp
    Json arms_lines() const;
    void read_arms(const Json& vm);
    std::optional<std::vector<uint8_t>> net_picture(const std::string& file) const;
    std::optional<std::vector<uint8_t>> net_text(const std::string& name) const; // "Fnt12x12.fnt|top|bottom|edge|text"
    mutable std::map<std::string, std::shared_ptr<force::NetFont>> net_fonts_;
    Json net_lines() const;
    void replay_net(const Json& vm);
    std::optional<int> gear_command(uint32_t id, const std::vector<int>& args);
    void begin_survival(int stage);
    void restore_gear(const Json& vm);
    bool finding_ = false; // between 0x1af and 0x1b0
    struct FightStart { // where another try begins
        VmSnapshot vm;
        std::vector<std::vector<int>> commands;
        BaldrGear gear;
        int bgm = -1, volume = 100;
    };
    std::unique_ptr<FightStart> fight_start_;
    std::unique_ptr<BaldrBattle> battle_;
    std::shared_ptr<force::Fight> net_;
    std::set<int> net_loops_;
    Json net_dive_, net_start_;
    std::unique_ptr<BaldrGear> gear_;

    struct Archive {
        struct Entry {
            PacArchive* pac = nullptr;
            const PacEntry* entry = nullptr;
        };
        std::unique_ptr<PacArchive> pac;
        // Dive1 overlay archives merged into this archive (Dive1/Visual.pac, Dive1/Voice.pac).
        // The Dive2 exe looks for Dive1 through HKCU\Software\GIGA\BALDRSKY\DIRECTORY, which
        // BaldrUtil.dll!InitDive1 writes as <cwd>\Dive1\. Entries already in pac keep precedence
        // (the only two overlapping files in this release are byte-identical).
        std::vector<std::unique_ptr<PacArchive>> extra_pacs;
        std::map<std::string, Entry> by_name; // lower-case UTF-8 name → PAC entry
        std::map<std::string, std::string> loose_files; // CPack::MountDirectory (0x437ef0): lower-case name → disk path
    };

    const ScriptProgram* load_program(const std::string& name);
    // Platinum (engine_platinum.cpp).
    std::vector<std::string> archive_files(const std::string& archive) const;
    std::optional<std::vector<uint8_t>> platinum_picture(const std::string& name) const;
    AssetRef find_force(const std::string& name, std::initializer_list<const char*> archives) const; // engine_force.cpp
    void apply_force_face(const std::string& code, int fade_ms);
    void name_platinum_rows();
    mutable std::map<std::string, std::unique_ptr<PlatinumFont>> platinum_fonts_;
    Json background_json(int row, const ImageEffect& effect);
    void load_global();
    std::string slot_path(int slot) const;
    AssetRef audio_file(const AudioRequest& request) const;

    std::string game_dir_, save_dir_;
    GameProfile profile_;
    ProgramText program_text_;
    std::map<std::string, Archive> archives_; // lower-case archive name
    std::map<std::string, std::unique_ptr<ScriptProgram>> programs_;
    std::unique_ptr<GameFiles> files_; // made when a script first asks
    GameFiles& files();
    std::map<std::string, std::unique_ptr<SpmFile>> spms_;
    mutable std::map<std::string, std::unique_ptr<NmvFile>> nmvs_;
    mutable std::vector<std::string> nmv_lru_;
    std::map<std::string, std::pair<int, int>> sizes_;
    mutable std::map<std::string, std::unique_ptr<FntFont>> fonts_; // null: no such file, or none that is one
    struct AlphaMap {
        int w = 0, h = 0;
        std::vector<uint8_t> alpha; // empty = treat all in-bounds pixels as opaque
    };
    std::map<std::string, AlphaMap> alpha_maps_;
    std::map<int, std::vector<uint8_t>> rules_;
    std::optional<std::vector<uint8_t>> curtain_tile_;
    std::unique_ptr<DatTable> visual_, stand_, stand_pos_, bgm_, event_table_, event_group_, buttons_, wallpapers_;

    SceneState scene_;
    std::unique_ptr<ScriptVm> vm_;

    int bgm_row_ = -1;
    int bgm2_row_ = -1;
    int bgm_bank_offset_ = 0; // Parfait Arrange/Classic bank offset (0 or 39)
    float bgm_request_volume_ = 1;
    float bgm_track_factor_ = 1; // Bgm.dat column 3 / 100 (Majikoi 0x41ce60, Aozora 0x402540, Parfait 0x4055e0)
    float bgm2_track_factor_ = 1;
    int bgm_table_row(int row) const;
    float bgm_track_factor(int row) const;
    bool speaker_ranges_built_ = false;
    std::vector<std::tuple<int, int, int>> speaker_ranges_; // (Char.dat row, first, last Stand.dat row)
    float bgm2_request_volume_ = 1;
    int auto_se_channel_ = 0;
    std::set<std::string> se_channels_;
    std::map<std::string, float> se_request_volumes_;
    float voice_request_volume_ = 1;
    std::set<int> cg_visuals_; // Visual.dat rows in CGMode.dat
    const std::vector<uint8_t>* movie_sound_ = nullptr; // SE channels played, for a stop of all (-1)
    bool stop_all_audio_ = false;
    bool unlock_all_ = false;
    std::vector<int> char_voice_switch_; // Char.dat column 2 per row (Majikoi voice switches)
    bool voice_switches_built_ = false;
    float bgm_volume_ = 1, se_volume_ = 1, voice_volume_ = 1; // set from the settings (the exe starts them at 16 / 32, 0x4083bf)
    int sysvoice_char_ = -1;
    int system_voice_character_ = -2;
    float sysvoice_volume_ = 1;
};

} // namespace nexas
