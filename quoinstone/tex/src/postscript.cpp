#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <locale>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>
#include <sys/stat.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include "../../../millstone/kernels/mulib-dvifont.h"
#include "engine.hpp"

char postscript_path[filenamesize + 2];

namespace {

struct FileCloser {
    void operator()(FILE *file) const { fclose(file); }
};

using File = std::unique_ptr<FILE, FileCloser>;

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class DviReader {
public:
    explicit DviReader(FILE *input) : input(input) {}

    uint32_t unsigned_value(unsigned count)
    {
        unsigned char bytes[4]{};
        read(bytes + 4 - count, count);
        uint32_t value;
        mulib_typecore_read32be({bytes, sizeof bytes}, 0, &value);
        return value;
    }

    int64_t signed_value(unsigned count)
    {
        const auto value = static_cast<int64_t>(unsigned_value(count));
        const int64_t range = int64_t{1} << (8 * count);
        return value < range / 2 ? value : value - range;
    }

    std::string text(size_t count)
    {
        std::string value(count, '\0');
        read(value.data(), count);
        return value;
    }

    int byte()
    {
        const int value = fgetc(input);
        if (value != EOF)
            ++offset;
        return value;
    }

    int64_t position() const { return offset; }

private:
    void read(void *bytes, size_t count)
    {
        require(fread(bytes, 1, count, input) == count, "truncated DVI");
        offset += count;
    }

    FILE *input;
    int64_t offset = 0;
};

struct FontDefinition {
    uint32_t checksum;
    uint32_t scale;
    uint32_t design;
    std::string name;
};

class Widths {
public:
    explicit Widths(const FontDefinition &font)
    {
        const std::string name = "TeXfonts:" + font.name + ".tfm";
        const std::string path = tex_resolve_input(name.c_str());
        std::ifstream input(path, std::ios::binary);
        if (!input)
            throw std::runtime_error("cannot open TFM for " + font.name + ": " + path);
        std::array<unsigned char, 2> header;
        require(static_cast<bool>(input.read(reinterpret_cast<char *>(header.data()), header.size())),
                "short TFM header");
        uint16_t words;
        mulib_typecore_read16be({header.data(), header.size()}, 0, &words);
        require(words >= 6 && words <= 32767, "invalid TFM length");
        std::vector<unsigned char> data(4u * words);
        data[0] = header[0];
        data[1] = header[1];
        require(static_cast<bool>(input.read(reinterpret_cast<char *>(data.data() + header.size()),
                                            data.size() - header.size())),
                "short TFM file");
        if (!mulib_dvifont_tfm_load({data.data(), data.size()}, font.scale, &metrics))
            throw std::runtime_error("invalid TFM tables for " + font.name);
        if (font.checksum != 0 && metrics.checksum != 0 && font.checksum != metrics.checksum)
            throw std::runtime_error("DVI/TFM checksum mismatch for " + font.name);
    }

    int64_t at(uint32_t code) const
    {
        int32_t advance;
        require(mulib_dvifont_tfm_advance(&metrics, code, &advance), "glyph is missing from TFM");
        return advance;
    }

private:
    mulib_dvifont_tfm_t metrics{};
};

struct OutlinePath {
    std::ostream &out;
    double x;
    double y;
    double scale;
    bool contour = false;

    void point(const FT_Vector *p) const
    {
        out << x + p->x * scale << ' ' << y + p->y * scale << ' ';
    }

    static int move(const FT_Vector *p, void *data)
    {
        auto &path = *static_cast<OutlinePath *>(data);
        if (path.contour)
            path.out << "closepath\n";
        path.contour = true;
        path.point(p);
        path.out << "moveto\n";
        return 0;
    }

    static int line(const FT_Vector *p, void *data)
    {
        auto &path = *static_cast<OutlinePath *>(data);
        path.point(p);
        path.out << "lineto\n";
        return 0;
    }

    static int cubic(const FT_Vector *p, const FT_Vector *q, const FT_Vector *end, void *data)
    {
        auto &path = *static_cast<OutlinePath *>(data);
        path.point(p);
        path.point(q);
        path.point(end);
        path.out << "curveto\n";
        return 0;
    }
};

struct FaceDeleter {
    void operator()(FT_Face face) const { FT_Done_Face(face); }
};

using Face = std::unique_ptr<FT_FaceRec, FaceDeleter>;

class Type1Fonts {
public:
    Type1Fonts()
    {
        require(FT_Init_FreeType(&library) == 0, "cannot initialize FreeType");
    }

    ~Type1Fonts()
    {
        faces.clear();
        FT_Done_FreeType(library);
    }

    FT_Face get(const std::string &name)
    {
        const auto found = faces.find(name);
        if (found != faces.end())
            return found->second.get();
        const std::string outline = name + ".pfb";
        const std::string path = tex_find_resource(outline.c_str(), "TEX82OUTLINES", "outlines");
        FT_Face raw;
        if (FT_New_Face(library, path.c_str(), 0, &raw) != 0)
            throw std::runtime_error("cannot load Type 1 outline for " + name + ": " + path);
        Face face(raw);
        require(raw->units_per_EM != 0 &&
                (FT_Select_Charmap(raw, FT_ENCODING_ADOBE_CUSTOM) == 0 ||
                 FT_Select_Charmap(raw, FT_ENCODING_ADOBE_STANDARD) == 0),
                "Type 1 font has no supported byte encoding");
        return faces.emplace(name, std::move(face)).first->second.get();
    }

private:
    FT_Library library{};
    std::map<std::string, Face> faces;
};

struct DviRegisters {
    int64_t h = 0, v = 0, w = 0, x = 0, y = 0, z = 0;
};

struct DviFont {
    FontDefinition definition;
    std::unique_ptr<Widths> widths;
    FT_Face face = nullptr;
};

class PostScriptDriver {
public:
    PostScriptDriver(FILE *input, FILE *output) : dvi(input), output(output)
    {
        page.imbue(std::locale::classic());
        page << std::fixed << std::setprecision(5);
    }

    void convert();

private:
    void write(std::string_view text)
    {
        require(fwrite(text.data(), 1, text.size(), output) == text.size(),
                "cannot write PostScript output");
    }
    void begin_page(int64_t offset);
    void end_page();
    void font_definition(unsigned length);
    void select_font(uint32_t number);
    void glyph(uint32_t code, bool advance);
    void rule(bool advance);
    void special(unsigned length);
    void postamble(int64_t offset);

    DviReader dvi;
    FILE *output;
    Type1Fonts outlines;
    std::map<uint32_t, DviFont> fonts;
    DviRegisters position;
    std::vector<DviRegisters> stack;
    std::ostringstream page;
    DviFont *current_font = nullptr;
    uint32_t numerator = 0, denominator = 0, magnification = 0;
    double unit = 0;
    double paper_width = 612, paper_height = 792;
    double previous_width = 0, previous_height = 0;
    int64_t previous_bop = -1;
    uint32_t page_count = 0;
    size_t max_stack = 0;
    bool page_open = false;
};

void PostScriptDriver::begin_page(int64_t offset)
{
    require(!page_open, "nested DVI page");
    dvi.text(40); // Ten TeX count registers; physical page order is the DVI order.
    require(dvi.signed_value(4) == previous_bop, "invalid DVI previous-page pointer");
    previous_bop = offset;
    position = {};
    current_font = nullptr;
    page_open = true;
}

void PostScriptDriver::end_page()
{
    require(page_open && stack.empty(), "unbalanced DVI page");
    ++page_count;
    std::ostringstream setup;
    setup.imbue(std::locale::classic());
    setup << "%%Page: " << page_count << ' ' << page_count << '\n'
          << std::fixed << std::setprecision(5);
    if (previous_width != paper_width || previous_height != paper_height) {
        setup << "<< /PageSize [" << paper_width << ' ' << paper_height << "] >> setpagedevice\n";
        previous_width = paper_width;
        previous_height = paper_height;
    }
    // DVI uses a downward vertical axis and a one-inch print origin. Glyphs
    // have upward coordinates relative to their baseline, as in PostScript.
    setup << "gsave 72 " << paper_height - 72 << " translate\n";
    write(setup.str());
    write(page.str());
    write("grestore showpage\n");
    page.str({});
    page.clear();
    page_open = false;
}

void PostScriptDriver::font_definition(unsigned length)
{
    const auto number = dvi.unsigned_value(length);
    FontDefinition definition{dvi.unsigned_value(4), dvi.unsigned_value(4),
                              dvi.unsigned_value(4), {}};
    const auto area_length = dvi.unsigned_value(1);
    const auto name_length = dvi.unsigned_value(1);
    definition.name = dvi.text(area_length + name_length);
    require(name_length != 0 && definition.scale > 0 && definition.scale < (1u << 27) &&
            definition.design > 0 && definition.name.find('\0') == std::string::npos,
            "invalid DVI font definition");
    const auto existing = fonts.find(number);
    if (existing != fonts.end()) {
        const auto &old = existing->second.definition;
        require(old.name == definition.name && old.scale == definition.scale &&
                old.design == definition.design && old.checksum == definition.checksum,
                "inconsistent DVI font definition");
        return;
    }
    fonts.emplace(number, DviFont{std::move(definition), nullptr, nullptr});
}

void PostScriptDriver::select_font(uint32_t number)
{
    const auto found = fonts.find(number);
    require(found != fonts.end(), "DVI selects an undefined font");
    current_font = &found->second;
    if (!current_font->widths) {
        current_font->widths = std::make_unique<Widths>(current_font->definition);
        current_font->face = outlines.get(current_font->definition.name);
    }
}

void PostScriptDriver::glyph(uint32_t code, bool advance)
{
    require(current_font != nullptr, "DVI glyph without a selected font");
    const auto width = current_font->widths->at(code);
    FT_Face face = current_font->face;
    const auto glyph_index = FT_Get_Char_Index(face, code);
    if (glyph_index == 0 ||
        FT_Load_Glyph(face, glyph_index, FT_LOAD_NO_SCALE | FT_LOAD_NO_BITMAP) != 0 ||
        face->glyph->format != FT_GLYPH_FORMAT_OUTLINE)
        throw std::runtime_error("missing or invalid outline for " + current_font->definition.name +
                                 " character " + std::to_string(code));
    if (face->glyph->outline.n_contours != 0) {
        const FT_Outline_Funcs functions{OutlinePath::move, OutlinePath::line, nullptr,
                                         OutlinePath::cubic, 0, 0};
        OutlinePath path{page, position.h * unit, -position.v * unit,
                         current_font->definition.scale * unit / face->units_per_EM};
        page << "newpath\n";
        require(FT_Outline_Decompose(&face->glyph->outline, &functions, &path) == 0,
                "cannot decode Type 1 glyph outline");
        page << "closepath fill\n";
    }
    if (advance)
        position.h += width;
}

void PostScriptDriver::rule(bool advance)
{
    const auto height = dvi.signed_value(4);
    const auto width = dvi.signed_value(4);
    if (height > 0 && width > 0)
        page << position.h * unit << ' ' << -position.v * unit << ' '
             << width * unit << ' ' << height * unit << " rectfill\n";
    if (advance)
        position.h += width;
}

double paper_dimension(std::istream &input)
{
    double size = 0;
    char first = 0, second = 0;
    require(static_cast<bool>(input >> size >> first >> second), "invalid DVI papersize");
    const std::string suffix{first, second};
    static const std::map<std::string, double> units{
        {"bp", 1.0}, {"pt", 72.0 / 72.27}, {"in", 72.0},
        {"cm", 72.0 / 2.54}, {"mm", 72.0 / 25.4}, {"sp", 72.0 / (72.27 * 65536.0)}
    };
    const auto found = units.find(suffix);
    require(found != units.end() && std::isfinite(size) && size > 0, "invalid DVI papersize");
    const double points = size * found->second;
    require(points <= 14400, "DVI paper dimension exceeds 200 inches");
    return points;
}

void PostScriptDriver::special(unsigned length)
{
    const auto size = dvi.unsigned_value(length);
    require(size <= 4096, "unsupported long DVI special");
    const auto text = dvi.text(size);
    if (text.empty() || text == "header=l3backend-dvips.pro")
        return; // The LaTeX backend declares its prolog even when it emits no drawing specials.
    if (text.compare(0, 10, "papersize=") == 0) {
        std::istringstream input(text.substr(10));
        input.imbue(std::locale::classic());
        const auto width = paper_dimension(input);
        char comma = 0;
        require(static_cast<bool>(input >> comma) && comma == ',', "invalid DVI papersize");
        const auto height = paper_dimension(input);
        require((input >> std::ws).peek() == EOF, "invalid DVI papersize");
        require(page_count == 0 || (width == paper_width && height == paper_height),
                "DVI papersize changes after the first page");
        paper_width = width;
        paper_height = height;
        return;
    }
    throw std::runtime_error("unsupported DVI special: " + text.substr(0, 96));
}

void PostScriptDriver::postamble(int64_t offset)
{
    require(!page_open && page_count != 0, "DVI has no complete pages");
    require(dvi.signed_value(4) == previous_bop && dvi.unsigned_value(4) == numerator &&
            dvi.unsigned_value(4) == denominator && dvi.unsigned_value(4) == magnification,
            "invalid DVI postamble");
    dvi.text(8); // Maximum page dimensions; paper is selected independently.
    require(dvi.unsigned_value(2) >= max_stack && dvi.unsigned_value(2) == page_count,
            "invalid DVI postamble page or stack count");
    auto op = dvi.unsigned_value(1);
    while (op == 138 || (op >= 243 && op <= 246)) {
        if (op != 138)
            font_definition(op - 242);
        op = dvi.unsigned_value(1);
    }
    require(op == 249 && dvi.signed_value(4) == offset && dvi.unsigned_value(1) == 2,
            "invalid DVI post-postamble");
    unsigned padding = 0;
    for (int byte = dvi.byte(); byte != EOF; byte = dvi.byte()) {
        require(byte == 223, "invalid DVI trailer padding");
        if (padding < 4)
            ++padding;
    }
    require(padding == 4, "truncated DVI trailer");
}

void PostScriptDriver::convert()
{
    require(dvi.unsigned_value(1) == 247 && dvi.unsigned_value(1) == 2,
            "expected TeX DVI format (id 2)");
    numerator = dvi.unsigned_value(4);
    denominator = dvi.unsigned_value(4);
    magnification = dvi.unsigned_value(4);
    require(numerator && denominator && magnification, "invalid DVI scale");
    unit = (72.0 / 254000.0) * numerator / denominator * (magnification / 1000.0);
    dvi.text(dvi.unsigned_value(1)); // Preamble comment.
    write("%!PS-Adobe-3.0\n%%Creator: Quoinstone TeX\n%%Pages: (atend)\n%%EndComments\n");
    for (;;) {
        const auto offset = dvi.position();
        const auto op = dvi.unsigned_value(1);
        if (op == 138)
            continue;
        if (op == 139) {
            begin_page(offset);
        } else if (op == 140) {
            end_page();
        } else if (op >= 243 && op <= 246) {
            font_definition(op - 242);
        } else if (op == 248) {
            postamble(offset);
            break;
        } else {
            require(page_open, "DVI page command outside a page");
            if (op <= 127)         glyph(op, true);
            else if (op <= 131)    glyph(dvi.unsigned_value(op - 127), true);
            else if (op == 132)    rule(true);
            else if (op <= 136)    glyph(dvi.unsigned_value(op - 132), false);
            else if (op == 137)    rule(false);
            else if (op == 141) {
                require(stack.size() < 65535, "DVI stack too deep");
                stack.push_back(position);
                if (max_stack < stack.size())
                    max_stack = stack.size();
            } else if (op == 142) {
                require(!stack.empty(), "DVI stack underflow");
                position = stack.back();
                stack.pop_back();
            } else if (op <= 146) position.h += dvi.signed_value(op - 142);
            else if (op == 147)    position.h += position.w;
            else if (op <= 151)   position.h += (position.w = dvi.signed_value(op - 147));
            else if (op == 152)   position.h += position.x;
            else if (op <= 156)   position.h += (position.x = dvi.signed_value(op - 152));
            else if (op <= 160)   position.v += dvi.signed_value(op - 156);
            else if (op == 161)   position.v += position.y;
            else if (op <= 165)   position.v += (position.y = dvi.signed_value(op - 161));
            else if (op == 166)   position.v += position.z;
            else if (op <= 170)   position.v += (position.z = dvi.signed_value(op - 166));
            else if (op <= 234)   select_font(op - 171);
            else if (op <= 238)   select_font(dvi.unsigned_value(op - 234));
            else if (op <= 242)   special(op - 238);
            else                 throw std::runtime_error("invalid DVI opcode " + std::to_string(op));
        }
    }
    write("%%Trailer\n%%Pages: " + std::to_string(page_count) + "\n%%EOF\n");
}

} // namespace

// Only replace an existing document after the entire DVI stream is rendered.
long long emit_postscript(FILE *input, const char *path)
{
    std::string temporary;
    try {
        require(!ferror(input) && fflush(input) == 0 && fseek(input, 0, SEEK_SET) == 0,
                "cannot prepare DVI stream");
        std::string pattern = std::string(path) + ".XXXXXX";
        const int fd = mkstemp(pattern.data());
        if (fd < 0)
            throw std::runtime_error(strerror(errno));
        temporary.swap(pattern);
        File output(fdopen(fd, "wb"));
        if (!output) {
            close(fd);
            throw std::runtime_error("cannot open temporary PostScript file");
        }
        PostScriptDriver(input, output.get()).convert();
        const auto size = ftello(output.get());
        const bool closed = fclose(output.release()) == 0;
        require(!ferror(input) && size >= 0 && closed, "error reading DVI or writing PostScript");
        if (rename(temporary.c_str(), path) != 0)
            throw std::runtime_error(strerror(errno));
        return size;
    } catch (const std::exception &error) {
        if (!temporary.empty())
            unlink(temporary.c_str());
        fprintf(stderr, "tex82ps: %s: %s\n", path, error.what());
        return -1;
    }
}

int convert_dvi_file(const char *input, const char *output)
{
    File dvi(fopen(input, "rb"));
    struct stat source{}, target{};
    if (!dvi || fstat(fileno(dvi.get()), &source) != 0 || !S_ISREG(source.st_mode)) {
        fprintf(stderr, "tex82ps: cannot open DVI file: %s\n", input);
        return 1;
    }
    if (lstat(output, &target) == 0 &&
        (!S_ISREG(target.st_mode) ||
         (source.st_dev == target.st_dev && source.st_ino == target.st_ino))) {
        fprintf(stderr, "tex82ps: invalid PostScript destination: %s\n", output);
        return 1;
    }
    return emit_postscript(dvi.get(), output) < 0 ? 1 : 0;
}
