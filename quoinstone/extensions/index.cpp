#include "index.h"
#include <algorithm>
#include <sstream>

namespace quotex {

struct IndexExtension::Impl {
    int columns = 2;
    std::string heading = "Index";
    bool letter_groups = true;
    std::vector<std::pair<std::string, std::string>> entries;
};

IndexExtension::IndexExtension() : impl_(std::make_unique<Impl>()) {}
IndexExtension::~IndexExtension() = default;

void IndexExtension::initialize(Engine& engine) {}
void IndexExtension::shutdown() {}
void IndexExtension::begin_document() {}
void IndexExtension::end_document() {}

void IndexExtension::add_entry(const std::string& term, const std::string& location,
                               const std::string& subterm) {
    impl_->entries.push_back({term + (subterm.empty() ? "" : ":" + subterm), location});
}

std::vector<std::pair<std::string,std::string>> IndexExtension::sorted_entries() const {
    auto entries = impl_->entries;
    std::sort(entries.begin(), entries.end());
    return entries;
}
std::string IndexExtension::generate_index() {
    auto entries = sorted_entries();
    std::ostringstream oss;
    oss << impl_->heading << "\n";
    for (const auto& [term, location] : entries) oss << term << " -> " << location << "\n";
    return oss.str();
}

void IndexExtension::set_columns(int n) { impl_->columns = n; }
void IndexExtension::set_heading(const std::string& heading) { impl_->heading = heading; }
void IndexExtension::set_letter_groups(bool enable) { impl_->letter_groups = enable; }

} // namespace quotex
