#include "type1_fonts.hpp"
#include <stdexcept>
#include <utility>

#ifdef POSTSCRIPT_WITH_TYPE1
#include <ccamr/ccamr.hpp>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_FONT_FORMATS_H
#include FT_OUTLINE_H
#include FT_TYPE1_TABLES_H
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace quoinstone::postscript::detail {
namespace {

bool supported_name(std::string_view name) {
    return !name.empty() && name.size() <= 127 &&
        std::all_of(name.begin(), name.end(), [](unsigned char ch) {
            return ch >= 33 && ch <= 126;
        });
}

struct Face {
    FT_Library library = nullptr;
    FT_Face face = nullptr;
    std::string encoding;

    Face() = default;
    Face(const Face&) = delete;
    Face& operator=(const Face&) = delete;

    ~Face() {
        if (library) FT_Done_FreeType(library);
    }

    bool read_encoding() {
        FT_Byte paint = 1;
        T1_EncodingType type = T1_ENCODING_TYPE_NONE;
        const char* format = FT_Get_Font_Format(face);
        if (!format || std::string_view(format) != "Type 1" ||
            face->units_per_EM != 1000 || !FT_HAS_GLYPH_NAMES(face) ||
            FT_Get_PS_Font_Value(face, PS_DICT_PAINT_TYPE, 0, &paint, sizeof(paint)) !=
                sizeof(paint) || paint != 0 ||
            FT_Get_PS_Font_Value(face, PS_DICT_ENCODING_TYPE, 0, &type, sizeof(type)) !=
                sizeof(type))
            return false;
        if (type == T1_ENCODING_TYPE_STANDARD) {
            encoding = "standard";
            return true;
        }
        if (type != T1_ENCODING_TYPE_ARRAY || FT_Select_Charmap(face, FT_ENCODING_ADOBE_CUSTOM))
            return false;
        for (FT_ULong code = 0; code < 256; ++code) {
            char glyph_name[128] = ".notdef";
            const auto index = FT_Get_Char_Index(face, code);
            if (index) {
                const auto size = FT_Get_PS_Font_Value(
                    face, PS_DICT_CHAR_STRING_KEY, index, glyph_name, sizeof(glyph_name));
                if (size <= 1 || size > static_cast<FT_Long>(sizeof(glyph_name)) ||
                    !supported_name(glyph_name))
                    return false;
            }
            encoding += glyph_name;
            encoding += ' ';
        }
        return true;
    }
};

struct MemoryFont {
    // FreeType borrows the memory; destroy the face before destroying the bytes.
    std::string bytes;
    Face font;

    explicit MemoryFont(std::string source) : bytes(std::move(source)) {
        if (FT_Init_FreeType(&font.library))
            throw std::runtime_error("unable to initialize FreeType");
        if (FT_New_Memory_Face(font.library, reinterpret_cast<const FT_Byte*>(bytes.data()),
                               static_cast<FT_Long>(bytes.size()), 0, &font.face) ||
            !font.read_encoding())
            throw std::invalid_argument("unsupported or malformed PostScript Type 1 font");
        // The text backend reports horizontal advances in normalized glyph units.
        constexpr FT_Fixed identity[] = {0x10000, 0, 0, 0x10000};
        for (FT_UInt i = 0; i < 4; ++i) {
            FT_Fixed value;
            if (FT_Get_PS_Font_Value(font.face, PS_DICT_FONT_MATRIX, i, &value, sizeof(value)) !=
                    sizeof(value) || value != identity[i])
                throw std::invalid_argument("unsupported PostScript Type 1 font matrix");
        }
    }
};

#ifdef POSTSCRIPT_TYPE1_FONT_DIR
// Keep paths entirely host-selected. PostScript names are matched against
// these aliases and never interpolated into a path.
struct FileFont {
    const char* alias;
    const char* face_name;
    bool custom_encoding = false;
    std::mutex lock;
    std::once_flag opened;
    Face font;
    bool valid = false;

    FileFont(const char* alias, const char* face_name, bool custom_encoding = false)
        : alias(alias), face_name(face_name), custom_encoding(custom_encoding) {}

    bool available() {
        std::call_once(opened, [&] {
            std::string path = POSTSCRIPT_TYPE1_FONT_DIR "/" + std::string(face_name);
            if (FT_Init_FreeType(&font.library)) return;
            // Ghostscript installs extensionless Type 1 files. URW's
            // standalone package installs the same faces with a .t1 suffix.
            if (FT_New_Face(font.library, path.c_str(), 0, &font.face) &&
                FT_New_Face(font.library, (path + ".t1").c_str(), 0, &font.face)) return;
            const char* name = FT_Get_Postscript_Name(font.face);
            valid = name && std::string_view(name) == face_name && font.read_encoding() &&
                custom_encoding == (font.encoding != "standard");
        });
        return valid;
    }
};

FileFont file_fonts[] = {
    {"Courier", "NimbusMonoPS-Regular"},
    {"Courier-Bold", "NimbusMonoPS-Bold"},
    {"Courier-Oblique", "NimbusMonoPS-Italic"},
    {"Courier-BoldOblique", "NimbusMonoPS-BoldItalic"},
    {"Helvetica", "NimbusSans-Regular"},
    {"Helvetica-Bold", "NimbusSans-Bold"},
    {"Helvetica-Oblique", "NimbusSans-Italic"},
    {"Helvetica-BoldOblique", "NimbusSans-BoldItalic"},
    {"Times-Roman", "NimbusRoman-Regular"},
    {"Times-Bold", "NimbusRoman-Bold"},
    {"Times-Italic", "NimbusRoman-Italic"},
    {"Times-BoldItalic", "NimbusRoman-BoldItalic"},
    {"Symbol", "StandardSymbolsPS", true},
    {"ZapfDingbats", "D050000L", true},
};
#endif

void append_number(std::string& output, FT_Pos value) {
    char buffer[32];
    const auto end = std::to_chars(buffer, buffer + sizeof(buffer), value);
    output.append(buffer, end.ptr);
}

struct Outline {
    std::string bytes;
    bool contour = false;

    void point(const FT_Vector& point) {
        bytes += ' ';
        append_number(bytes, point.x);
        bytes += ' ';
        append_number(bytes, point.y);
    }

    void close() {
        if (contour) bytes += "\nz";
    }

    static int move(const FT_Vector* to, void* context) {
        auto& outline = *static_cast<Outline*>(context);
        outline.close();
        outline.contour = true;
        outline.bytes += "\nm";
        outline.point(*to);
        return 0;
    }

    static int line(const FT_Vector* to, void* context) {
        auto& outline = *static_cast<Outline*>(context);
        outline.bytes += "\nl";
        outline.point(*to);
        return 0;
    }

    static int conic(const FT_Vector*, const FT_Vector*, void*) {
        return 1; // Type 1 outlines contain cubic curves and lines only.
    }

    static int cubic(const FT_Vector* first, const FT_Vector* second,
                     const FT_Vector* to, void* context) {
        auto& outline = *static_cast<Outline*>(context);
        outline.bytes += "\nc";
        outline.point(*first);
        outline.point(*second);
        outline.point(*to);
        return 0;
    }
};

ccamr::Value glyph(FT_Face face, const std::string& name, bool draw) {
    const auto index = name.find('\0') == name.npos ? FT_Get_Name_Index(face, name.c_str()) : 0;
    if (FT_Load_Glyph(face, index, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING |
                                      FT_LOAD_NO_BITMAP | FT_LOAD_IGNORE_TRANSFORM))
        return {};
    const auto slot = face->glyph;
    Outline outline;
    append_number(outline.bytes, slot->metrics.horiAdvance);
    if (draw && slot->format == FT_GLYPH_FORMAT_OUTLINE && slot->outline.n_points != 0) {
        // Reserve before entering FreeType's C callbacks. Each point needs
        // at most two signed long coordinates and separating characters.
        outline.bytes.reserve((slot->outline.n_points + slot->outline.n_contours + 1u) * 64);
        const FT_Outline_Funcs callbacks{Outline::move, Outline::line, Outline::conic,
                                        Outline::cubic, 0, 0};
        if (FT_Outline_Decompose(&slot->outline, &callbacks, &outline)) return {};
        outline.close();
    }
    return ccamr::Value(std::move(outline.bytes));
}

ccamr::Value font_field(const Face& font, std::span<const ccamr::Value> args) {
    const auto* field = args[1].as_string();
    if (*field == "bbox") {
        const auto& box = font.face->bbox;
        return ccamr::Value(std::to_string(box.xMin) + " " + std::to_string(box.yMin) +
                            " " + std::to_string(box.xMax) + " " + std::to_string(box.yMax));
    }
    if (*field == "encoding") return ccamr::Value(font.encoding);
    const auto* glyph_name = args.size() == 4 ? args[2].as_string() : nullptr;
    if (*field == "glyph" && glyph_name && args[3].is_boolean())
        return glyph(font.face, *glyph_name, args[3].truthy());
    return {};
}

constexpr const char* type1_catalog_key = "postscript.session.type1_fonts";

} // namespace

struct Type1Fonts::Impl {
    std::map<std::string, MemoryFont, std::less<>> fonts;

    static ccamr::Value font_info(ccamr::State& state, std::span<const ccamr::Value> args,
                                  ccamr::Span) {
        const auto* entry = state.find_value(type1_catalog_key);
        const auto* handle = entry ? entry->as_light_userdata() : nullptr;
        if (!handle) throw std::runtime_error("invalid PostScript Type 1 font callback");
        const auto& catalog = reinterpret_cast<const Impl*>(static_cast<std::uintptr_t>(*handle))->fonts;
        if (args.empty()) {
            std::string names;
            for (const auto& font : catalog) {
                names += font.first;
                names += ' ';
            }
#ifdef POSTSCRIPT_TYPE1_FONT_DIR
            for (auto& font : file_fonts) {
                if (catalog.find(font.alias) != catalog.end() || !font.available()) continue;
                names += font.alias;
                names += ' ';
            }
#endif
            return ccamr::Value(std::move(names));
        }
        const auto* name = args[0].as_string();
        if (!name || args.size() < 2 || !args[1].as_string()) return {};
        const auto found = catalog.find(*name);
        if (found != catalog.end()) return font_field(found->second.font, args);
#ifdef POSTSCRIPT_TYPE1_FONT_DIR
        for (auto& font : file_fonts) {
            if (*name != font.alias || !font.available()) continue;
            std::lock_guard guard(font.lock);
            return font_field(font.font, args);
        }
#endif
        return {};
    }
};

Type1Fonts::Type1Fonts(std::vector<Type1FontSource> sources)
    : impl_(std::make_unique<Impl>()) {
    constexpr std::size_t max_fonts = 64;
    constexpr std::size_t max_font_bytes = 4 * 1024 * 1024;
    constexpr std::size_t max_catalog_bytes = 32 * 1024 * 1024;
    if (sources.size() > max_fonts)
        throw std::invalid_argument("too many PostScript Type 1 fonts");
    std::size_t total_bytes = 0;
    for (auto& source : sources) {
        const auto size = source.bytes.size();
        if (!supported_name(source.name) || size == 0 || size > max_font_bytes ||
            size > max_catalog_bytes - total_bytes)
            throw std::invalid_argument("invalid PostScript Type 1 font catalog entry");
        if (!impl_->fonts.try_emplace(std::move(source.name), std::move(source.bytes)).second)
            throw std::invalid_argument("duplicate PostScript Type 1 font name");
        total_bytes += size;
    }
}

Type1Fonts::~Type1Fonts() = default;

void Type1Fonts::install(ccamr::State& state) const {
#ifndef POSTSCRIPT_TYPE1_FONT_DIR
    if (impl_->fonts.empty()) return;
#endif
    const auto context = static_cast<ccamr::LightUserdata>(reinterpret_cast<std::uintptr_t>(impl_.get()));
    if (!state.register_value(type1_catalog_key, ccamr::Value(context)) ||
        !state.register_function("ps_type1_font", &Impl::font_info))
        throw std::runtime_error("unable to initialize PostScript Type 1 fonts");
}

} // namespace quoinstone::postscript::detail

#else
namespace quoinstone::postscript::detail {
struct Type1Fonts::Impl {};

Type1Fonts::Type1Fonts(std::vector<Type1FontSource> sources) {
    if (!sources.empty())
        throw std::invalid_argument("PostScript Type 1 font support is disabled");
}

Type1Fonts::~Type1Fonts() = default;

void Type1Fonts::install(ccamr::State&) const {}
}
#endif
