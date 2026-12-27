#pragma once

#include "scene.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace nexas {

// What the frontend draws each frame, back to front. Coordinates are in the 800x600 game screen.
// Sprites name a texture by id (see Game::texture_info); text items reference UTF-8 in the frame's
// string blob and are already laid out (one run of one size on one row).
enum class DrawKind : int32_t {
    Sprite = 0,       // texture id, source rect → destination rect
    Fill = 1,         // colour → destination rect
    Text = 2,         // string → at (x, y): glyphs h high, w wide (horizontal scale w / h)
    GroupBegin = 3,   // items up to GroupEnd form a picture drawn as one layer (transitions):
                      //   texture = group id (stable while it lasts), opacity, aux = rule (0 = fade), aux2 = cut
    GroupEnd = 4,
    SpriteQuad = 5,   // as Sprite, drawn onto the quad's four corners (a 3D turn in perspective)
    MaskBegin = 6,    // as Sprite, but not drawn: items up to MaskEnd show only through its alpha (× opacity)
    MaskEnd = 7,
};

// A sprite's aux: how the exe's Direct3D draw puts it on the screen, with v = opacity. Sprites go
// through 0x517230, which keeps the picture's own alpha in every mode (ALPHAARG1 = TEXTURE):
//   0x80 (and 0): alpha = picture alpha × v
//   1: exe blit 0: the picture at full strength, its own alpha kept, v ignored (0x517298; on
//      0x5177c0, for pictures without alpha, a copy with blending off, 0x51782e)
//   0x10: colour × v, picture alpha kept
//   0x20: whitened by v (pixel shader 0x632d10), picture alpha kept
//   0x100: added: dst + src × v (SRCALPHA, ONE)
//   0x200: subtracted: max(0, dst - src × v) (0x517b2f: invert, add, invert)
//   0x100000: 0x80, then 0x100, both at v
//   0x2000: added: dst + src × color (ONE, ONE; texture × diffuse = color, 0xRRGGBB): the save
//           list's glow
enum DrawFlags : int32_t {
    DrawWorld = 1,    // part of the game world (thumbnails, screenshots draw only these)
    DrawBold = 2,     // text: bold
    DrawNoOutline = 4,
    DrawGradient = 8, // text: vertical gradient from color to color2 over the glyphs
    // text: (x, y) is the centre of the run's ink box — the furthest glyph edges with the outline
    // (CString +0xb8 / +0xbc, 0x46963c / 0x469684) — placed at x - width / 2, y - height / 2
    // (toward zero), as CConfigString does (0x45bf17-0x45bf71). Only the frontend measures glyphs.
    DrawInkCentre = 16,
};

#pragma pack(push, 4)
struct DrawItem {
    int32_t kind = 0;
    int32_t texture = 0;   // sprite: texture id; text: offset in the string blob; group: id
    int32_t length = 0;    // text: UTF-8 byte length
    int32_t flags = 0;
    float sx = 0, sy = 0, sw = 0, sh = 0;  // sprite: source rect; text: char width, char height
    float x = 0, y = 0, w = 0, h = 0;      // destination
    float opacity = 1;
    float angle = 0;                       // degrees, around (ox, oy)
    float ox = 0, oy = 0;
    uint32_t color = 0xFFFFFFFF;           // ARGB: fill / text colour
    uint32_t color2 = 0xFFFFFFFF;          // text: gradient bottom colour
    uint32_t color3 = 0xFF000000;          // text: outline colour
    float outline = 0;                     // text: outline width
    float clip_x = 0, clip_y = 0, clip_w = 0, clip_h = 0; // clip_w <= 0: none
    int32_t aux = 0, aux2 = 0;             // sprite: aux = the exe's blit flag (DrawItem blit below)
    float quad[8] = {};                    // SpriteQuad: the source rect's corners on screen (TL, TR, BR, BL)
};
#pragma pack(pop)

// A texture the frontend loads once: a file from an archive (or a file on disk), decoded and
// with an image effect applied to the whole bitmap.
struct TextureKey {
    std::string archive, file; // archive empty: file is a path on disk (save thumbnails)
    bool keyed = false;        // 24-bit BMP with black transparent
    ImageEffect effect;
    std::string mask_archive, mask_file; // optional .fil / -msk.bmp alpha mask
    std::string patch_archive, patch_file; // optional keyed BMP face patch composited before mask/effect
    int patch_x = 0, patch_y = 0;

    bool operator<(const TextureKey& o) const {
        if (archive != o.archive) return archive < o.archive;
        if (file != o.file) return file < o.file;
        if (keyed != o.keyed) return keyed < o.keyed;
        if (mask_archive != o.mask_archive) return mask_archive < o.mask_archive;
        if (mask_file != o.mask_file) return mask_file < o.mask_file;
        if (patch_archive != o.patch_archive) return patch_archive < o.patch_archive;
        if (patch_file != o.patch_file) return patch_file < o.patch_file;
        if (patch_x != o.patch_x) return patch_x < o.patch_x;
        if (patch_y != o.patch_y) return patch_y < o.patch_y;
        if (effect.flags != o.effect.flags) return effect.flags < o.effect.flags;
        if (effect.v1 != o.effect.v1) return effect.v1 < o.effect.v1;
        if (effect.v2 != o.effect.v2) return effect.v2 < o.effect.v2;
        return effect.v3 < o.effect.v3;
    }
};

class DrawList {
public:
    std::vector<DrawItem> items;
    std::string strings;

    void clear() {
        items.clear();
        strings.clear();
    }
    DrawItem& add(DrawKind kind) {
        items.emplace_back();
        items.back().kind = static_cast<int32_t>(kind);
        return items.back();
    }
    int32_t add_string(const std::string& s) {
        auto offset = static_cast<int32_t>(strings.size());
        strings += s;
        return offset;
    }
};

} // namespace nexas
