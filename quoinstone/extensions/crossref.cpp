#include "crossref.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace quotex {

struct CrossrefExtension::Impl {
    std::string aux_file;
    std::unordered_map<std::string, std::string> labels;
    std::unordered_map<std::string, std::string> titles;
    std::vector<TocEntry> toc;
};

CrossrefExtension::CrossrefExtension() : impl_(std::make_unique<Impl>()) {}
CrossrefExtension::~CrossrefExtension() = default;

void CrossrefExtension::initialize(Engine& engine) {}
void CrossrefExtension::shutdown() {}
void CrossrefExtension::begin_document() {}
void CrossrefExtension::end_document() {}

void CrossrefExtension::define_label(const std::string& name, const std::string& value) {
    impl_->labels[name] = value;
}
void CrossrefExtension::define_title(const std::string& name, const std::string& title) {
    impl_->titles[name] = title;
}
bool CrossrefExtension::contains_label(const std::string& name) const {
    return impl_->labels.contains(name);
}
std::string CrossrefExtension::resolve_label(const std::string& name) const {
    auto it = impl_->labels.find(name);
    return it == impl_->labels.end() ? std::string{} : it->second;
}

std::string CrossrefExtension::ref(const std::string& label) { return resolve_label(label); }
std::string CrossrefExtension::pageref(const std::string& label) { return resolve_label(label); }
std::string CrossrefExtension::nameref(const std::string& label) {
    auto title=impl_->titles.find(label);
    return title==impl_->titles.end()?resolve_label(label):title->second;
}

void CrossrefExtension::add_toc_entry(const std::string& title, int level, int page) {
    impl_->toc.emplace_back(title, level, page);
}
std::vector<CrossrefExtension::TocEntry> CrossrefExtension::toc_entries() const { return impl_->toc; }
std::string CrossrefExtension::generate_toc() {
    std::ostringstream oss;
    for (const auto& [title, level, page] : impl_->toc) {
        oss << std::string(static_cast<size_t>(level), ' ') << title << " .... " << page << "\n";
    }
    return oss.str();
}
std::string CrossrefExtension::generate_lof() { return generate_toc(); }
std::string CrossrefExtension::generate_lot() { return generate_toc(); }

void CrossrefExtension::set_aux_file(const std::string& path) { impl_->aux_file = path; }
void CrossrefExtension::write_aux_file() {
    if (impl_->aux_file.empty()) return;
    std::ofstream out(impl_->aux_file);
    for (const auto& [name, value] : impl_->labels) out << name << "=" << value << "\n";
}
void CrossrefExtension::read_aux_file() {
    if (impl_->aux_file.empty()) return;
    std::ifstream in(impl_->aux_file);
    std::string line;
    while (std::getline(in, line)) {
        auto pos = line.find('=');
        if (pos == std::string::npos) continue;
        impl_->labels[line.substr(0, pos)] = line.substr(pos + 1);
    }
}

} // namespace quotex
