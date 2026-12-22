#include <postscript/pdf.hpp>

#define MULIB_IMPL_TYPECORE
#define MULIB_IMPL_PDFCOLOR
#define MULIB_IMPL_PDFMATRIX
#define MULIB_IMPL_PDFSTRUCTURE
#include <mulib-pdfcolor.h>
#include <mulib-pdfmatrix.h>
#include <mulib-pdfstructure.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <zlib.h>

namespace quoinstone::postscript {
namespace {

constexpr std::size_t max_pages = 1024;
constexpr std::size_t max_stream_bytes = 64 * 1024 * 1024;
constexpr int precision = 9;
constexpr double units = 1e9;

struct PdfBuffer {
    mulib_typecore_buf_t data{};

    PdfBuffer() = default;
    PdfBuffer(const PdfBuffer&) = delete;
    PdfBuffer& operator=(const PdfBuffer&) = delete;
    ~PdfBuffer() { mulib_typecore_free(&data); }

    void append(std::string_view text) {
        if (!mulib_typecore_append(&data, text.data(), text.size()))
            throw std::bad_alloc{};
    }

    mulib_typecore_slice_t slice() const { return {data.data, data.size}; }

    std::string_view text() const {
        return {reinterpret_cast<const char*>(data.data), data.size};
    }
};

mulib_typecore_slice_t as_slice(std::string_view text) {
    return {reinterpret_cast<const unsigned char*>(text.data()), text.size()};
}

void check_number(double number) {
    if (!std::isfinite(number) || std::abs(number) > 1e7)
        throw std::invalid_argument("PDF operand outside supported numeric range");
}

double rounded(double number) {
    check_number(number);
    return std::round(number * units) / units;
}

void write_number(PdfBuffer& buffer, double number) {
    check_number(number);
    char text[32];
    const auto result = std::to_chars(text, text + sizeof(text), number,
                                      std::chars_format::fixed, precision);
    if (result.ec != std::errc{}) throw std::runtime_error("PDF number formatting failed");
    auto* end = result.ptr;
    while (end[-1] == '0') --end;
    if (end[-1] == '.') --end;
    buffer.append({text, static_cast<std::size_t>(end - text)});
    buffer.append(" ");
}

void write_path(PdfBuffer& out, const RecordedPath& path,
                const mulib_pdfmatrix_t* inverse = nullptr) {
    bool has_subpath = false;
    for (const auto& segment : path) {
        std::string_view command;
        std::size_t coordinates = 0;
        switch (segment.operation) {
        case PathOperation::move_to: command = "m\n"; coordinates = 2; break;
        case PathOperation::line_to: command = "l\n"; coordinates = 2; break;
        case PathOperation::curve_to: command = "c\n"; coordinates = 6; break;
        case PathOperation::close_path: command = "h\n"; break;
        default: throw std::invalid_argument("unknown PDF path operation");
        }
        if (segment.operation == PathOperation::move_to) has_subpath = true;
        else if (!has_subpath) throw std::invalid_argument("PDF path without an initial move");
        for (std::size_t i = 0; i < coordinates; i += 2) {
            double x = segment.points[i], y = segment.points[i + 1];
            if (inverse && !mulib_pdfmatrix_point(inverse, x, y, &x, &y))
                throw std::invalid_argument("PDF stroke path transform out of range");
            write_number(out, x);
            write_number(out, y);
        }
        out.append(command);
    }
}

void write_color(PdfBuffer& out, const RecordedMark& mark, bool stroke) {
    mulib_pdfcolor_space_t space;
    std::size_t count;
    if (mark.color_space == "DeviceGray") {
        space = MULIB_PDFCOLOR_GRAY;
        count = 1;
    } else if (mark.color_space == "DeviceRGB") {
        space = MULIB_PDFCOLOR_RGB;
        count = 3;
    } else if (mark.color_space == "DeviceCMYK") {
        space = MULIB_PDFCOLOR_CMYK;
        count = 4;
    } else {
        throw std::invalid_argument("unsupported PDF color space: " + mark.color_space);
    }
    if (mark.color.size() != count ||
        std::any_of(mark.color.begin(), mark.color.end(),
                    [](double value) { return !(value >= 0 && value <= 1); }))
        throw std::invalid_argument("invalid PDF color components");
    const auto target = stroke ? MULIB_PDFCOLOR_STROKE : MULIB_PDFCOLOR_FILL;
    if (!mulib_pdfcolor_emit(&out.data, space, target, mark.color.data(), count))
        throw std::bad_alloc{};
}

void write_stroke(PdfBuffer& out, const RecordedMark& mark) {
    const auto& ctm = mark.ctm;
    // The path already contains all construction transforms. Only the linear
    // paint-time CTM affects the pen. Undo it on the path points so that PDF's
    // CTM changes the stroke style while leaving the geometry where it was.
    const mulib_pdfmatrix_t pen{rounded(ctm[0]), rounded(ctm[1]),
                               rounded(ctm[2]), rounded(ctm[3]), 0, 0};
    mulib_pdfmatrix_t inverse{};
    if (!mulib_pdfmatrix_inverse(&pen, &inverse))
        throw std::invalid_argument("singular PDF stroke matrix");
    for (double coefficient : {pen.a, pen.b, pen.c, pen.d})
        write_number(out, coefficient);
    out.append("0 0 cm\n");

    const auto& style = mark.stroke;
    if (style.line_cap > 2 || style.line_join > 2 || style.miter_limit < 1)
        throw std::invalid_argument("invalid PDF stroke style");
    write_number(out, std::abs(style.width));
    out.append("w\n");
    write_number(out, style.line_cap);
    out.append("J\n");
    write_number(out, style.line_join);
    out.append("j\n");
    write_number(out, style.miter_limit);
    out.append("M\n[");
    // Materialize the even-length cycle. Some PDF consumers reduce the
    // phase modulo the array length before alternating dash and gap.
    const std::size_t repetitions = 1 + style.dash.size() % 2;
    double period = 0;
    for (std::size_t i = 0; i < repetitions * style.dash.size(); ++i) {
        const auto dash = style.dash[i % style.dash.size()];
        if (dash < 0) throw std::invalid_argument("negative PDF dash length");
        const auto length = rounded(dash);
        period += length;
        write_number(out, length);
    }
    out.append("] ");
    double phase = 0;
    if (!style.dash.empty()) {
        if (period == 0) throw std::invalid_argument("PDF dash period rounds to zero");
        check_number(style.dash_offset);
        phase = std::fmod(style.dash_offset, period);
        if (phase < 0) phase += period;
    }
    write_number(out, phase);
    out.append("d\n");

    write_path(out, mark.path, &inverse);
    out.append("S\n");
}

bool custom_color_procedure(const RecordedMark& mark, const char* name) {
    const auto entry = mark.details.find(name);
    if (entry == mark.details.end()) return false;
    const auto* procedure = std::get_if<OpaqueOutputValue>(&entry->second.value);
    return !procedure || procedure->kind != "empty-procedure";
}

void write_mark(PdfBuffer& out, const RecordedMark& mark) {
    switch (mark.operation) {
    case PaintOperation::stroke:
    case PaintOperation::fill:
    case PaintOperation::even_odd_fill: break;
    case PaintOperation::shading: throw std::invalid_argument("PDF shading is unsupported");
    default: throw std::invalid_argument("unknown PDF paint operation");
    }
    if (mark.pattern_cell || mark.details.count("pattern") || mark.color_space == "Pattern")
        throw std::invalid_argument("PDF patterns are unsupported");
    if (mark.details.count("halftone"))
        throw std::invalid_argument("PDF halftones are unsupported");
    if (custom_color_procedure(mark, "black_generation") ||
        custom_color_procedure(mark, "undercolor_removal"))
        throw std::invalid_argument("custom PostScript black generation or undercolor removal");
    if (mark.path.empty() ||
        std::any_of(mark.clip.begin(), mark.clip.end(),
                    [](const ClipIntersection& entry) { return entry.path.empty(); })) return;

    out.append("q\n");
    if (mark.page_clip_size) {
        out.append("0 0 ");
        for (double dimension : *mark.page_clip_size) {
            if (dimension <= 0) throw std::invalid_argument("invalid PDF page clip");
            write_number(out, dimension);
        }
        out.append("re W n\n");
    }
    for (const auto& entry : mark.clip) {
        write_path(out, entry.path);
        out.append(entry.rule == FillRule::nonzero ? "W n\n" : "W* n\n");
    }
    const bool stroke = mark.operation == PaintOperation::stroke;
    write_color(out, mark, stroke);
    if (stroke) {
        write_stroke(out, mark);
    } else {
        write_path(out, mark.path);
        out.append(mark.operation == PaintOperation::fill ? "f\n" : "f*\n");
    }
    out.append("Q\n");
}

} // namespace

std::string encode_pdf(const std::vector<RecordedPage>& pages) {
    if (pages.empty()) throw std::invalid_argument("PostScript emitted no pages");
    if (pages.size() > max_pages) throw std::length_error("PDF page limit reached");
    std::vector<PdfBuffer> dictionaries(pages.size());
    std::vector<PdfBuffer> streams(pages.size());
    std::vector<mulib_typecore_slice_t> objects(2 + 2 * pages.size());
    objects[0] = as_slice("<< /Type /Catalog /Pages 2 0 R >>");
    std::string tree = "<< /Type /Pages /Count " + std::to_string(pages.size()) + " /Kids [";
    std::size_t stream_bytes = 0;

    for (std::size_t i = 0; i < pages.size(); ++i) {
        const auto& page = pages[i];
        const auto page_id = 3 + 2 * i;
        tree += std::to_string(page_id) + " 0 R ";
        auto& dictionary = dictionaries[i];
        dictionary.append("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ");
        for (double dimension : {page.width_points, page.height_points}) {
            if (!(dimension >= 0.001 && dimension <= 14400))
                throw std::invalid_argument("PDF page dimensions must be 0.001 to 14400 points");
            write_number(dictionary, dimension);
        }
        dictionary.append("] /Resources << >> /Contents ");
        dictionary.append(std::to_string(page_id + 1));
        dictionary.append(" 0 R >>");
        objects[page_id - 1] = dictionary.slice();

        PdfBuffer contents;
        for (const auto& mark : page.marks) {
            try {
                write_mark(contents, mark);
            } catch (const std::invalid_argument& error) {
                throw std::invalid_argument("page " + std::to_string(i + 1) + ": " + error.what());
            }
            if (contents.data.size > max_stream_bytes - stream_bytes)
                throw std::length_error("PDF content stream limit reached");
        }
        stream_bytes += contents.data.size;
        auto& stream = streams[i];
        // Keep small or incompressible streams unfiltered; the filter and
        // zlib wrapper can otherwise make them larger than the original.
        uLongf compressed_size = compressBound(static_cast<uLong>(contents.data.size));
        std::string compressed(compressed_size, '\0');
        const auto status = compress2(reinterpret_cast<Bytef*>(compressed.data()),
                                      &compressed_size, contents.data.data,
                                      static_cast<uLong>(contents.data.size), Z_DEFAULT_COMPRESSION);
        if (status != Z_OK) throw std::runtime_error("PDF stream compression failed");
        compressed.resize(compressed_size);
        if (compressed.size() + sizeof(" /Filter /FlateDecode") - 1 < contents.data.size) {
            stream.append("<< /Length ");
            stream.append(std::to_string(compressed.size()));
            stream.append(" /Filter /FlateDecode >>\nstream\n");
            stream.append(compressed);
            stream.append("\nendstream");
        } else if (!mulib_pdfstructure_stream(contents.slice(), &stream.data)) {
            throw std::bad_alloc{};
        }
        objects[page_id] = stream.slice();
    }
    tree += "] >>";
    objects[1] = as_slice(tree);
    PdfBuffer document;
    if (!mulib_pdfstructure_write(objects.data(), objects.size(), 1, 0, &document.data))
        throw std::bad_alloc{};
    return std::string(document.text());
}

} // namespace quoinstone::postscript
