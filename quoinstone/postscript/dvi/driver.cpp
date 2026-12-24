#include <postscript/dvi.hpp>
#include <mulib-dvifont.h>
#include <mulib-pdfstructure.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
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

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

namespace quoinstone::postscript {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t max_bytes = 128 * 1024 * 1024;

void require(bool condition, const char *message)
{
    if (!condition)
        throw std::runtime_error(message);
}

class DviReader {
public:
    explicit DviReader(std::string_view input) : input(input) {}

    uint32_t unsigned_value(unsigned count)
    {
        uint32_t value = 0;
        require(count <= input.size() - offset, "truncated DVI");
        while (count--) value = (value << 8) | static_cast<unsigned char>(input[offset++]);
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
        require(count <= input.size() - offset, "truncated DVI");
        const auto value = input.substr(offset, count);
        offset += count;
        return std::string(value);
    }

    int byte()
    {
        return offset == input.size() ? EOF : static_cast<unsigned char>(input[offset++]);
    }

    int64_t position() const { return offset; }

private:
    std::string_view input;
    std::size_t offset = 0;
};

fs::path resource(const std::vector<fs::path>& paths, const std::string& name)
{
    for (const auto& directory : paths) {
        const auto path = directory / name;
        if (fs::is_regular_file(path)) return path;
    }
    throw std::runtime_error("cannot find DVI font resource: " + name);
}

struct FontDefinition {
    uint32_t checksum;
    uint32_t scale;
    uint32_t design;
    std::string name;
};

class Widths {
public:
    Widths(const FontDefinition &font, const std::vector<fs::path>& paths)
    {
        const auto path = resource(paths, font.name + ".tfm");
        std::ifstream input(path, std::ios::binary);
        if (!input)
            throw std::runtime_error("cannot open TFM for " + font.name + ": " + path.string());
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
    bool pdf;
    bool contour = false;

    void point(const FT_Vector *p) const
    {
        out << x + p->x * scale << ' ' << y + p->y * scale << ' ';
    }

    static int move(const FT_Vector *p, void *data)
    {
        auto &path = *static_cast<OutlinePath *>(data);
        if (path.contour)
            path.out << (path.pdf ? "h\n" : "closepath\n");
        path.contour = true;
        path.point(p);
        path.out << (path.pdf ? "m\n" : "moveto\n");
        return 0;
    }

    static int line(const FT_Vector *p, void *data)
    {
        auto &path = *static_cast<OutlinePath *>(data);
        path.point(p);
        path.out << (path.pdf ? "l\n" : "lineto\n");
        return 0;
    }

    static int cubic(const FT_Vector *p, const FT_Vector *q, const FT_Vector *end, void *data)
    {
        auto &path = *static_cast<OutlinePath *>(data);
        path.point(p);
        path.point(q);
        path.point(end);
        path.out << (path.pdf ? "c\n" : "curveto\n");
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

    FT_Face get(const std::string &name, const std::vector<fs::path>& paths)
    {
        const auto found = faces.find(name);
        if (found != faces.end())
            return found->second.get();
        const auto path = resource(paths, name + ".pfb");
        FT_Face raw;
        if (FT_New_Face(library, path.c_str(), 0, &raw) != 0)
            throw std::runtime_error("cannot load Type 1 outline for " + name + ": " + path.string());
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

class DviDriver {
public:
    DviDriver(std::string_view input, DviOptions options, bool pdf)
        : dvi(input), options(std::move(options)), pdf(pdf)
    {
        require(input.size() <= max_bytes, "DVI input exceeds size limit");
        page.imbue(std::locale::classic());
        page << std::fixed << std::setprecision(5);
    }

    DviOutput convert();

private:
    struct PdfPage {
        std::string size, content;
    };
    void write(std::string_view text)
    {
        require(text.size() <= max_bytes - output.size(), "PostScript output exceeds size limit");
        output.append(text);
    }
    std::string encode_pdf() const;
    void begin_page(int64_t offset);
    void end_page();
    void font_definition(unsigned length);
    void select_font(uint32_t number);
    void glyph(uint32_t code, bool advance);
    void rule(bool advance);
    void special(unsigned length);
    void postamble(int64_t offset);

    DviReader dvi;
    DviOptions options;
    bool pdf;
    std::string output;
    std::vector<PdfPage> pdf_pages;
    std::size_t content_bytes = 0;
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

void DviDriver::begin_page(int64_t offset)
{
    require(!page_open, "nested DVI page");
    require(page_count < options.max_pages && page_count < 65535, "DVI page count exceeds limit");
    dvi.text(40); // Ten TeX count registers; physical page order is the DVI order.
    require(dvi.signed_value(4) == previous_bop, "invalid DVI previous-page pointer");
    previous_bop = offset;
    position = {};
    current_font = nullptr;
    page_open = true;
}

void DviDriver::end_page()
{
    require(page_open && stack.empty(), "unbalanced DVI page");
    ++page_count;
    std::ostringstream setup;
    setup.imbue(std::locale::classic());
    setup << std::fixed << std::setprecision(5);
    auto content = page.str();
    require(content.size() <= max_bytes - content_bytes, "DVI page content exceeds size limit");
    content_bytes += content.size();
    if (pdf) {
        setup << paper_width << ' ' << paper_height;
        std::ostringstream matrix;
        matrix.imbue(std::locale::classic());
        matrix << std::fixed << std::setprecision(5) << "q 1 0 0 1 72 " << paper_height - 72 << " cm\n";
        pdf_pages.push_back({setup.str(), matrix.str() + std::move(content) + "Q\n"});
    } else {
        setup << "%%Page: " << page_count << ' ' << page_count << '\n';
        if (previous_width != paper_width || previous_height != paper_height) {
            setup << "<< /PageSize [" << paper_width << ' ' << paper_height << "] >> setpagedevice\n";
            previous_width = paper_width;
            previous_height = paper_height;
        }
        // DVI uses a downward vertical axis and a one-inch print origin.
        setup << "gsave 72 " << paper_height - 72 << " translate\n";
        write(setup.str());
        write(content);
        write("grestore showpage\n");
    }
    page.str({});
    page.clear();
    page_open = false;
}

void DviDriver::font_definition(unsigned length)
{
    const auto number = dvi.unsigned_value(length);
    FontDefinition definition{dvi.unsigned_value(4), dvi.unsigned_value(4),
                              dvi.unsigned_value(4), {}};
    const auto area_length = dvi.unsigned_value(1);
    const auto name_length = dvi.unsigned_value(1);
    // DVI area is a historical path hint. Only the host chooses font directories.
    dvi.text(area_length);
    definition.name = dvi.text(name_length);
    require(name_length != 0 && definition.scale > 0 && definition.scale < (1u << 27) &&
            definition.design > 0 &&
            definition.name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == std::string::npos,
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

void DviDriver::select_font(uint32_t number)
{
    const auto found = fonts.find(number);
    require(found != fonts.end(), "DVI selects an undefined font");
    current_font = &found->second;
    if (!current_font->widths) {
        current_font->widths = std::make_unique<Widths>(current_font->definition, options.metrics);
        current_font->face = outlines.get(current_font->definition.name, options.outlines);
    }
}

void DviDriver::glyph(uint32_t code, bool advance)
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
                         current_font->definition.scale * unit / face->units_per_EM, pdf};
        if (!pdf) page << "newpath\n";
        require(FT_Outline_Decompose(&face->glyph->outline, &functions, &path) == 0,
                "cannot decode Type 1 glyph outline");
        page << (pdf ? "h f\n" : "closepath fill\n");
    }
    if (advance)
        position.h += width;
}

void DviDriver::rule(bool advance)
{
    const auto height = dvi.signed_value(4);
    const auto width = dvi.signed_value(4);
    if (height > 0 && width > 0)
        page << position.h * unit << ' ' << -position.v * unit << ' '
             << width * unit << ' ' << height * unit << (pdf ? " re f\n" : " rectfill\n");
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

void DviDriver::special(unsigned length)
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

void DviDriver::postamble(int64_t offset)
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

DviOutput DviDriver::convert()
{
    require(dvi.unsigned_value(1) == 247 && dvi.unsigned_value(1) == 2,
            "expected TeX DVI format (id 2)");
    numerator = dvi.unsigned_value(4);
    denominator = dvi.unsigned_value(4);
    magnification = dvi.unsigned_value(4);
    require(numerator && denominator && magnification, "invalid DVI scale");
    unit = (72.0 / 254000.0) * numerator / denominator * (magnification / 1000.0);
    dvi.text(dvi.unsigned_value(1)); // Preamble comment.
    if (!pdf) write("%!PS-Adobe-3.0\n%%Creator: Quoinstone TeX\n%%Pages: (atend)\n%%EndComments\n");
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
            require(page.tellp() >= 0 && static_cast<std::size_t>(page.tellp()) <= max_bytes - content_bytes,
                    "DVI page content exceeds size limit");
        }
    }
    if (pdf) return {encode_pdf(), page_count};
    write("%%Trailer\n%%Pages: " + std::to_string(page_count) + "\n%%EOF\n");
    return {std::move(output), page_count};
}

std::string DviDriver::encode_pdf() const
{
    struct Buffer {
        mulib_typecore_buf_t data{};
        ~Buffer() { mulib_typecore_free(&data); }
    };
    auto slice = [](std::string_view text) {
        return mulib_typecore_slice_t{reinterpret_cast<const unsigned char*>(text.data()), text.size()};
    };
    std::string tree = "<< /Type /Pages /Count " + std::to_string(pdf_pages.size()) + " /Kids [";
    std::vector<std::string> dictionaries(pdf_pages.size());
    std::vector<Buffer> streams(pdf_pages.size());
    std::vector<mulib_typecore_slice_t> objects(2 + 2 * pdf_pages.size());
    objects[0] = slice("<< /Type /Catalog /Pages 2 0 R >>");
    for (std::size_t i = 0; i < pdf_pages.size(); ++i) {
        const auto& page = pdf_pages[i];
        const auto id = 3 + 2 * i;
        tree += std::to_string(id) + " 0 R ";
        dictionaries[i] = "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + page.size +
                          "] /Resources << >> /Contents " + std::to_string(id + 1) + " 0 R >>";
        objects[id - 1] = slice(dictionaries[i]);
        auto& stream = streams[i].data;
        if (!mulib_pdfstructure_stream(slice(page.content), &stream)) throw std::bad_alloc{};
        objects[id] = {stream.data, stream.size};
    }
    tree += "] >>";
    objects[1] = slice(tree);
    Buffer pdf;
    if (!mulib_pdfstructure_write(objects.data(), objects.size(), 1, 0, &pdf.data)) throw std::bad_alloc{};
    return std::string(reinterpret_cast<const char*>(pdf.data.data), pdf.data.size);
}

void add_search_path(std::vector<fs::path>& paths, const char* name)
{
    const char* setting = std::getenv(name);
    if (!setting) return;
    const std::string_view path(setting);
    for (std::size_t start = 0; start < path.size();) {
        const auto end = path.find(':', start);
        const auto entry = path.substr(start, end - start);
        if (!entry.empty()) paths.emplace_back(entry);
        if (end == path.npos) break;
        start = end + 1;
    }
}

DviOutput convert(std::string_view input, DviOptions options, bool pdf)
{
    add_search_path(options.metrics, "TFMFONTS");
    add_search_path(options.metrics, "TEXFONTS");
    add_search_path(options.outlines, "T1FONTS");
    if (const auto* data = std::getenv("QUOINTEX_TEXLIB"); data && *data) {
        options.metrics.emplace_back(data);
        options.outlines.push_back(fs::path(data) / "outlines");
    }
    const auto data = bundled_texlib();
    if (!data.empty()) {
        options.metrics.push_back(data);
        options.outlines.push_back(data / "outlines");
    }
    return DviDriver(input, std::move(options), pdf).convert();
}

}

fs::path bundled_texlib()
{
    std::error_code error;
    const auto executable = fs::read_symlink("/proc/self/exe", error);
    if (!error) {
        const auto relative = executable.parent_path() / QUOINSTONE_TEXLIB_RELATIVE;
        if (fs::is_directory(relative)) return relative.lexically_normal();
    }
    for (const auto& path : {fs::path(QUOINSTONE_TEXLIB_SOURCE), fs::path(QUOINSTONE_TEXLIB_INSTALL)})
        if (fs::is_directory(path)) return path;
    return {};
}

DviOutput dvi_to_pdf(std::string_view input, const DviOptions& options)
{
    return convert(input, options, true);
}

DviOutput dvi_to_postscript(std::string_view input, const DviOptions& options)
{
    return convert(input, options, false);
}

}
