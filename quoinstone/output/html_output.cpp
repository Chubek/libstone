#include "html_output.h"
#include "../core/typesetter.h"
#include <fstream>
#include <unordered_map>

namespace quotex {

namespace {

std::string escape_html(const std::string& s) {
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

struct HTMLOutput::Impl {
    std::string output_path;
    std::string css_path;
    std::string html_template;
    bool semantic_tags = true;
    bool mathjax = true;
    bool responsive = true;
    bool xhtml = false;
    std::string buffer;
    std::unordered_map<std::string, std::string> metadata;
};

HTMLOutput::HTMLOutput() : impl_(std::make_unique<Impl>()) {}
HTMLOutput::~HTMLOutput() = default;

void HTMLOutput::begin_document(const std::string& title, const PageSpec& spec) {
    impl_->buffer = std::string(impl_->xhtml ? "<?xml version=\"1.0\"?><html xmlns=\"http://www.w3.org/1999/xhtml\"><head><title>" : "<html><head><title>") + escape_html(title) + "</title>";
    if (!impl_->css_path.empty())
        impl_->buffer += "<link rel=\"stylesheet\" href=\"" + escape_html(impl_->css_path) +
                         (impl_->xhtml ? "\" />" : "\">");
    impl_->buffer += "</head><body>";
    (void)spec;
}

void HTMLOutput::end_document() {
    impl_->buffer += "</body></html>";
}

void HTMLOutput::begin_page(int page_number) {
    // HTML doesn't have explicit pages, but we can add page markers
}

void HTMLOutput::end_page() {}

void HTMLOutput::output_node(const TypesetNode& node) {
    impl_->buffer += escape_html(node.text);
    for (const auto& child : node.children) if (child) output_node(*child);
}

void HTMLOutput::set_output_path(const std::string& path) { impl_->output_path = path; }
void HTMLOutput::set_metadata(const std::string& key, const std::string& value) { if (!key.empty()) impl_->metadata[key] = value; }
void HTMLOutput::flush() {
    if (impl_->output_path.empty()) return;
    std::ofstream out(impl_->output_path, std::ios::binary | std::ios::trunc);
    if (out) out << impl_->buffer;
}

void HTMLOutput::set_css_path(const std::string& path) { impl_->css_path = path; }
void HTMLOutput::set_template(const std::string& html_template) { impl_->html_template = html_template; }
void HTMLOutput::enable_semantic_tags(bool enable) { impl_->semantic_tags = enable; }
void HTMLOutput::enable_mathjax(bool enable) { impl_->mathjax = enable; }
void HTMLOutput::enable_responsive(bool enable) { impl_->responsive = enable; }
void HTMLOutput::set_xhtml(bool enable) { impl_->xhtml = enable; }

const std::string& HTMLOutput::buffer() const { return impl_->buffer; }

} // namespace quotex
