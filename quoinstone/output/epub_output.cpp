#include "epub_output.h"
#include "../core/typesetter.h"
#include <fstream>
#include <unordered_map>

namespace domtex {

namespace {

std::string escape_xml(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    for (char c : s) {
        switch (c) {
            case '&': r += "&amp;"; break;
            case '<': r += "&lt;"; break;
            case '>': r += "&gt;"; break;
            case '"': r += "&quot;"; break;
            default: r += c; break;
        }
    }
    return r;
}

} // namespace

struct EPUBOutput::Impl {
    std::string output_path;
    std::string epub_version = "3.0";
    std::string cover_image;
    std::string language = "en";
    std::string isbn;
    std::string publisher;
    std::string rights;
    std::string buffer;
    std::unordered_map<std::string, std::string> metadata;
};

EPUBOutput::EPUBOutput() : impl_(std::make_unique<Impl>()) {}
EPUBOutput::~EPUBOutput() = default;

void EPUBOutput::begin_document(const std::string& title, const PageSpec& spec) {
    impl_->buffer = "EPUB " + impl_->epub_version + "\n";
    impl_->buffer += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    impl_->buffer += "<package version=\"" + escape_xml(impl_->epub_version) + "\" xml:lang=\"" +
                     escape_xml(impl_->language) + "\">\n";
    impl_->buffer += "<metadata><title>" + escape_xml(title) + "</title>";
    for (const auto& [key, value] : impl_->metadata) {
        impl_->buffer += "<meta property=\"" + escape_xml(key) + "\">" + escape_xml(value) + "</meta>";
    }
    impl_->buffer += "</metadata>\n<document>";
    (void)spec;
}

void EPUBOutput::end_document() {
    impl_->buffer += "</document>\n</package>\n";
}

void EPUBOutput::begin_page(int page_number) {
    impl_->buffer += "<page index=\"" + std::to_string(page_number) + "\">";
}
void EPUBOutput::end_page() { impl_->buffer += "</page>\n"; }

void EPUBOutput::output_node(const TypesetNode& node) {
    impl_->buffer += escape_xml(node.text);
    for (const auto& child : node.children) if (child) output_node(*child);
}

void EPUBOutput::set_output_path(const std::string& path) { impl_->output_path = path; }
void EPUBOutput::set_metadata(const std::string& key, const std::string& value) { if (!key.empty()) impl_->metadata[key] = value; }
void EPUBOutput::flush() {
    if (impl_->output_path.empty()) return;
    std::ofstream out(impl_->output_path, std::ios::binary | std::ios::trunc);
    if (out) out << impl_->buffer;
}

void EPUBOutput::set_epub_version(const std::string& version) { impl_->epub_version = version; }
void EPUBOutput::set_cover_image(const std::string& path) { impl_->cover_image = path; }
void EPUBOutput::add_chapter(const std::string& title, const std::string& id) {
    impl_->buffer += "<chapter id=\"" + escape_xml(id) + "\">" + escape_xml(title) + "</chapter>\n";
}
void EPUBOutput::set_language(const std::string& lang) { impl_->language = lang; }
void EPUBOutput::set_isbn(const std::string& isbn) { impl_->isbn = isbn; }
void EPUBOutput::set_publisher(const std::string& publisher) { impl_->publisher = publisher; }
void EPUBOutput::set_rights(const std::string& rights) { impl_->rights = rights; }

const std::string& EPUBOutput::buffer() const { return impl_->buffer; }

} // namespace domtex
