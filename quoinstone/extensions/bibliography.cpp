#include "bibliography.h"
#include <algorithm>
#include <sstream>
#include <fstream>

namespace quotex {

struct BibliographyExtension::Impl {
    std::string style = "apa";
    SortOrder sort_order = SortOrder::ByAuthor;
    std::vector<std::string> entries;
};

BibliographyExtension::BibliographyExtension() : impl_(std::make_unique<Impl>()) {}
BibliographyExtension::~BibliographyExtension() = default;

void BibliographyExtension::initialize(Engine& engine) {}
void BibliographyExtension::shutdown() {}
void BibliographyExtension::begin_document() {}
void BibliographyExtension::end_document() {}

bool BibliographyExtension::load_database(const std::string& path) {
    if (path.empty()) return false;
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) if (!line.empty()) impl_->entries.push_back(line);
    return true;
}

void BibliographyExtension::set_style(const std::string& style) { impl_->style = style; }
std::string BibliographyExtension::cite(const std::string& key) { return "[" + key + "]"; }
std::string BibliographyExtension::generate_bibliography() {
    auto entries = impl_->entries;
    std::sort(entries.begin(), entries.end());
    std::ostringstream oss;
    for (const auto& entry : entries) oss << entry << "\n";
    return oss.str();
}
void BibliographyExtension::set_sort_order(SortOrder order) { impl_->sort_order = order; }

} // namespace quotex
