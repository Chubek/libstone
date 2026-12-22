#include "pdf_output.h"
#include "../core/page_builder.h"
#include "../core/typesetter.h"
#include <fstream>
#include <unordered_map>
#include <algorithm>
#include <vector>
#include <sstream>
#include <ctime>
#include <filesystem>
#include <iomanip>

namespace quotex {

namespace {

// --- minimal PDF string helpers ---------------------------------------

std::string pdf_escape(const std::string& s) {
    std::string r;
    r.reserve(s.size() + 8);
    for (unsigned char c : s) {
        if (c == '(' || c == ')' || c == '\\') { r += '\\'; r += static_cast<char>(c); }
        else if (c >= 0x20 && c <= 0x7E) r += static_cast<char>(c);
        else {
            char buf[6];
            std::snprintf(buf, sizeof(buf), "\\%03o", c);
            r += buf;
        }
    }
    return r;
}

std::string pdf_date() {
    std::time_t t = std::time(nullptr);
    const std::tm* utc = std::gmtime(&t);
    if (!utc) return {};
    std::ostringstream output;
    output << "D:" << std::put_time(utc, "%Y%m%d%H%M%SZ");
    return output.str();
}

// --- font metrics for the base 14 PDF fonts --------------------------
// Default: Courier (monospace), 12 pt.  These are rough metrics.

struct PDFFont {
    std::string name;
    std::string embedded_data;
    int first_char = 32;
    std::vector<int> widths;       // fixed-width fallback
    int ascent = 750;              // ~ 12 * 1000 / 12
    int descent = -250;
    int cap_height = 562;
    int stem_v = 50;
    int avg_width = 600;           // Courier avg
    int max_width = 600;
    int missing_width = 600;
    int flags = 33;                // monospace
    std::vector<int> bbox = {-23, -250, 715, 805};
};

PDFFont make_courier_font() {
    PDFFont f;
    f.name = "Courier";
    f.widths.assign(224, 600); // 32..255 all 600
    return f;
}

PDFFont make_default_font() {
    PDFFont font;
    font.widths.assign(224, 500);
    font.flags = 32;
    font.bbox = {-500, -500, 1500, 1200};

    const std::vector<std::pair<std::filesystem::path, std::string>> candidates = {
        {"/usr/share/fonts/TTF/DejaVuSansMono.ttf", "DOMTEX+DejaVuSansMono"},
        {"/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", "DOMTEX+DejaVuSansMono"},
        {std::filesystem::path(DOMWEAVE_SOURCE_DIR) /
             "third_party/harfbuzz/util/gpu/default-font.ttf",
         "DOMTEX+Parastoo"},
    };
    for (const auto& [path, name] : candidates) {
        std::ifstream input(path, std::ios::binary);
        if (!input) continue;
        font.name = name;
        font.embedded_data.assign(std::istreambuf_iterator<char>(input),
                                  std::istreambuf_iterator<char>());
        return font;
    }
    return make_courier_font();
}

// --- minimal PDF builder class ----------------------------------------

class PDFBuilder {
public:
    struct Object {
        int number = 0;
        std::uint64_t offset = 0;
        std::string data;
    };

    explicit PDFBuilder(const std::string& title)
        : title_(title), font_(make_default_font()) {}

    int add_object(std::string data) {
        int num = static_cast<int>(objects_.size()) + 1;
        objects_.push_back({num, 0, std::move(data)});
        return num;
    }

    int reserve_object() {
        return add_object({});
    }

    void set_object(int number, std::string data) {
        objects_.at(static_cast<std::size_t>(number - 1)).data = std::move(data);
    }

    int catalog_ref() const { return catalog_ref_; }
    int pages_ref() const { return pages_ref_; }

    void reserve_pages() {
        pages_ref_ = reserve_object();
    }

    // Add a page with a content-stream object.
    int add_page(const PageSpec& spec, const std::string& content,
                 int& out_content_obj) {
        auto stream_obj_num = add_object(make_stream(content));
        out_content_obj = stream_obj_num;

        std::ostringstream os;
        os << "<< /Type /Page\n"
           << "   /Parent " << pages_ref_ << " 0 R\n"
           << "   /MediaBox [ 0 0 "
           << spec.width << " " << spec.height << " ]\n"
           << "   /Contents " << stream_obj_num << " 0 R\n"
           << "   /Resources << /Font << /F1 " << font_obj_ref_ << " 0 R >> >>\n"
           << ">>\n";
        return add_object(os.str());
    }

    // Build the font descriptor and font dictionary once.
    void build_font_objects() {
        int font_file_ref = 0;
        if (!font_.embedded_data.empty()) {
            std::ostringstream stream;
            stream << "<< /Length " << font_.embedded_data.size()
                   << " /Length1 " << font_.embedded_data.size() << " >>\n"
                   << "stream\n";
            std::string data = stream.str();
            data.append(font_.embedded_data);
            data += "\nendstream\n";
            font_file_ref = add_object(std::move(data));
        }

        // Font descriptor
        std::ostringstream fd;
        fd << "<< /Type /FontDescriptor\n"
           << "   /FontName /" << font_.name << "\n"
           << "   /Flags " << font_.flags << "\n"
           << "   /FontBBox [ " << font_.bbox[0] << " " << font_.bbox[1]
           << " " << font_.bbox[2] << " " << font_.bbox[3] << " ]\n"
           << "   /ItalicAngle 0\n"
           << "   /Ascent " << font_.ascent << "\n"
           << "   /Descent " << font_.descent << "\n"
           << "   /CapHeight " << font_.cap_height << "\n"
           << "   /StemV " << font_.stem_v << "\n"
           << "   /AvgWidth " << font_.avg_width << "\n"
           << "   /MaxWidth " << font_.max_width << "\n"
           << "   /MissingWidth " << font_.missing_width << "\n";
        if (font_file_ref != 0) {
            fd << "   /FontFile2 " << font_file_ref << " 0 R\n";
        }
        fd << ">>\n";
        font_desc_ref_ = add_object(fd.str());

        // Font dictionary
        std::ostringstream fo;
        fo << "<< /Type /Font\n"
           << "   /Subtype /" << (font_file_ref != 0 ? "TrueType" : "Type1") << "\n"
           << "   /BaseFont /" << font_.name << "\n"
           << "   /Encoding /WinAnsiEncoding\n"
           << "   /FirstChar " << font_.first_char << "\n"
           << "   /LastChar " << (font_.first_char + static_cast<int>(font_.widths.size()) - 1) << "\n"
           << "   /Widths [";
        for (size_t i = 0; i < font_.widths.size(); ++i) {
            if (i % 16 == 0) fo << "\n     ";
            fo << font_.widths[i];
            if (i + 1 < font_.widths.size()) fo << " ";
        }
        fo << " ]\n"
           << "   /FontDescriptor " << font_desc_ref_ << " 0 R\n"
           << ">>\n";
        font_obj_ref_ = add_object(fo.str());
    }

    // Write the complete PDF to an ostream.
    void write(std::ostream& out, const std::string& version) {
        // Header
        out << "%PDF-" << version << "\n%\xE2\xE3\xCF\xD3\n";

        // Write objects, recording byte offsets
        for (auto& obj : objects_) {
            obj.offset = static_cast<std::uint64_t>(out.tellp());
            out << obj.number << " 0 obj\n"
                << obj.data
                << "endobj\n";
        }

        std::uint64_t xref_offset = static_cast<std::uint64_t>(out.tellp());

        // Cross-reference table
        out << "xref\n"
            << "0 " << (objects_.size() + 1) << "\n"
            << "0000000000 65535 f \n";
        for (const auto& obj : objects_) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%010lu 00000 n \n",
                          static_cast<unsigned long>(obj.offset));
            out << buf;
        }

        // Trailer
        out << "trailer\n"
            << "<< /Size " << (objects_.size() + 1) << "\n"
            << "   /Root " << catalog_ref_ << " 0 R\n"
            << "   /Info " << info_ref_ << " 0 R\n"
            << ">>\n"
            << "startxref\n"
            << xref_offset << "\n"
            << "%%EOF\n";
    }

    void build_catalog() {
        std::ostringstream os;
        os << "<< /Type /Catalog\n"
           << "   /Pages " << pages_ref_ << " 0 R\n"
           << ">>\n";
        catalog_ref_ = add_object(os.str());
    }

    void build_pages() {
        std::ostringstream os;
        os << "<< /Type /Pages\n"
           << "   /Kids [";
        for (int ref : page_refs_) os << " " << ref << " 0 R";
        os << " ]\n"
           << "   /Count " << page_refs_.size() << "\n"
           << ">>\n";
        set_object(pages_ref_, os.str());
    }

    void build_info() {
        const auto metadata_value = [this](const std::string& key,
                                           const std::string& fallback) {
            const auto found = metadata_.find(key);
            return found == metadata_.end() ? fallback : found->second;
        };
        std::ostringstream os;
        os << "<< /Title (" << pdf_escape(title_) << ")\n"
           << "   /Author (" << pdf_escape(metadata_value("author", "QuoTeX")) << ")\n"
           << "   /Subject ("
           << pdf_escape(metadata_value("subject", "Document generated by QuoTeX")) << ")\n"
           << "   /Producer (QuoTeX)\n"
           << "   /Creator (QuoTeX)\n"
           << "   /CreationDate (" << pdf_date() << ")\n"
           << "   /ModDate (" << pdf_date() << ")\n"
           << ">>\n";
        info_ref_ = add_object(os.str());
    }

    void add_page_ref(int ref) { page_refs_.push_back(ref); }
    void set_metadata(const std::unordered_map<std::string, std::string>& metadata) {
        metadata_ = metadata;
    }

private:
    static std::string make_stream(const std::string& data) {
        std::ostringstream os;
        os << "<< /Length " << data.size() << " >>\n"
           << "stream\n"
           << data
           << "\nendstream\n";
        return os.str();
    }

    std::string title_;
    PDFFont font_;
    std::unordered_map<std::string, std::string> metadata_;
    std::vector<Object> objects_;
    std::vector<int> page_refs_;
    int catalog_ref_ = 0;
    int pages_ref_ = 0;
    int info_ref_ = 0;
    int font_obj_ref_ = 0;
    int font_desc_ref_ = 0;
};

// --- convert TypesetNode tree to a PDF content stream ------------------

void collect_text(const TypesetNode& node, std::string& text) {
    switch (node.type) {
        case NodeType::Glyph:
        case NodeType::Ligature:
        case NodeType::Math:
        case NodeType::Mark:
        case NodeType::Dir:
            text += node.text;
            break;
        case NodeType::Glue:
            text.push_back(' ');
            break;
        case NodeType::Boundary:
            text += "    ";
            break;
        default:
            break;
    }
    for (const auto& child : node.children) {
        if (child) collect_text(*child, text);
    }
}

std::vector<std::string> wrap_text(const std::string& text, std::size_t columns) {
    std::vector<std::string> lines;
    std::string line;
    std::string word;
    const auto flush_word = [&]() {
        if (word.empty()) return;
        if (!line.empty() && line.size() + word.size() + 1 > columns) {
            lines.push_back(std::move(line));
            line.clear();
        }
        if (!line.empty()) line.push_back(' ');
        line += word;
        word.clear();
    };

    for (unsigned char character : text) {
        if (character >= 0x80) {
            word.push_back('?');
        } else if (character == '\n') {
            flush_word();
            if (!line.empty()) lines.push_back(std::move(line));
            line.clear();
        } else if (std::isspace(character)) {
            flush_word();
        } else {
            word.push_back(static_cast<char>(character));
        }
    }
    flush_word();
    if (!line.empty()) lines.push_back(std::move(line));
    if (lines.empty()) lines.emplace_back();
    return lines;
}

std::vector<std::string> typeset_to_pdf_pages(const TypesetNode& node,
                                              const PageSpec& spec) {
    std::string text;
    collect_text(node, text);

    const int left = spec.left_margin > 0 ? spec.left_margin : 72;
    const int right = spec.right_margin > 0 ? spec.right_margin : 72;
    const int top = spec.top_margin > 0 ? spec.top_margin : 72;
    const int bottom = spec.bottom_margin > 0 ? spec.bottom_margin : 72;
    const int usable_width = std::max(60, spec.width - left - right);
    const int usable_height = std::max(14, spec.height - top - bottom);
    const std::size_t columns = static_cast<std::size_t>(std::max(10, usable_width / 6));
    const std::size_t lines_per_page =
        static_cast<std::size_t>(std::max(1, usable_height / 14));
    const auto lines = wrap_text(text, columns);

    std::vector<std::string> pages;
    for (std::size_t start = 0; start < lines.size(); start += lines_per_page) {
        std::ostringstream content;
        content << "BT\n"
                << "/F1 10 Tf\n"
                << "14 TL\n"
                << "1 0 0 1 " << left << " " << (spec.height - top) << " Tm\n";
        const std::size_t end = std::min(lines.size(), start + lines_per_page);
        for (std::size_t index = start; index < end; ++index) {
            content << "(" << pdf_escape(lines[index]) << ") Tj\n";
            if (index + 1 < end) content << "T*\n";
        }
        content << "ET\n";
        pages.push_back(content.str());
    }
    return pages;
}

} // namespace

struct PDFOutput::Impl {
    std::string output_path;
    int compression_level = 6;
    std::string pdf_version = "1.7";
    bool tagged_pdf = false;
    bool pdf_a = false;
    std::string title;
    std::unordered_map<std::string, std::string> metadata;
    PageSpec spec;
    std::vector<std::string> page_contents;
    std::string buffer;
};

PDFOutput::PDFOutput() : impl_(std::make_unique<Impl>()) {}
PDFOutput::~PDFOutput() = default;

void PDFOutput::begin_document(const std::string& title, const PageSpec& spec) {
    impl_->title = title;
    impl_->spec = spec;
    impl_->page_contents.clear();
    impl_->buffer.clear();
}

void PDFOutput::end_document() {
    PageSpec spec = impl_->spec;
    if (spec.width <= 0) spec.width = 612;
    if (spec.height <= 0) spec.height = 792;
    if (impl_->page_contents.empty()) impl_->page_contents.emplace_back();

    PDFBuilder builder(impl_->title);
    builder.set_metadata(impl_->metadata);
    builder.build_font_objects();
    builder.build_info();
    builder.reserve_pages();

    for (const auto& content : impl_->page_contents) {
        int stream_object = 0;
        const int page_ref = builder.add_page(spec, content, stream_object);
        builder.add_page_ref(page_ref);
    }

    builder.build_pages();
    builder.build_catalog();

    std::ostringstream output;
    builder.write(output, impl_->pdf_version);
    impl_->buffer = output.str();
}

void PDFOutput::begin_page(int page_number) {
    (void)page_number;
    impl_->page_contents.emplace_back();
}

void PDFOutput::end_page() {
    // page content already built
}

void PDFOutput::output_node(const TypesetNode& node) {
    if (impl_->page_contents.empty()) impl_->page_contents.emplace_back();
    PageSpec spec = impl_->spec;
    if (spec.width <= 0) spec.width = 612;
    if (spec.height <= 0) spec.height = 792;
    const auto pages = typeset_to_pdf_pages(node, spec);
    impl_->page_contents.back() += pages.front();
    impl_->page_contents.insert(impl_->page_contents.end(),
                                std::next(pages.begin()), pages.end());
}

void PDFOutput::set_output_path(const std::string& path) { impl_->output_path = path; }
void PDFOutput::set_metadata(const std::string& key, const std::string& value) {
    if (!key.empty()) impl_->metadata[key] = value;
}
void PDFOutput::flush() {
    if (impl_->output_path.empty()) return;
    if (impl_->buffer.empty()) end_document();

    std::ofstream out(impl_->output_path, std::ios::binary | std::ios::trunc);
    if (out) out.write(impl_->buffer.data(), static_cast<std::streamsize>(impl_->buffer.size()));
}

void PDFOutput::set_compression(int level) { impl_->compression_level = std::clamp(level, 0, 9); }
void PDFOutput::add_annotation(const std::string& type, const std::string& rect,
                               const std::string& content) {
    (void)type; (void)rect; (void)content;
    // TODO: implement PDF annotations
}
void PDFOutput::add_bookmark(const std::string& title, int page, int level) {
    (void)title; (void)page; (void)level;
    // TODO: implement PDF outlines
}
void PDFOutput::set_pdf_version(const std::string& version) { impl_->pdf_version = version; }
void PDFOutput::enable_tagged_pdf(bool enable) { impl_->tagged_pdf = enable; }
void PDFOutput::enable_pdf_a(bool enable) { impl_->pdf_a = enable; }

const std::string& PDFOutput::buffer() const { return impl_->buffer; }

} // namespace quotex
