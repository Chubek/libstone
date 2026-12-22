#include "page_builder.h"
#include "typesetter.h"
#include "../extensions/extensions.h"
#include "../output/output_driver.h"

namespace quotex {

namespace {

std::unique_ptr<TypesetNode> clone_node(const TypesetNode& node) {
    auto copy = std::make_unique<TypesetNode>();
    copy->type = node.type;
    copy->text = node.text;
    copy->value = node.value;
    for (const auto& child : node.children) {
        if (child) {
            copy->children.push_back(clone_node(*child));
        }
    }
    return copy;
}

} // namespace

struct PageBuilder::Impl {
    PageSpec spec;
    int pages = 0;
    std::vector<std::unique_ptr<TypesetNode>> stored_pages;
};

PageBuilder::PageBuilder() : impl_(std::make_unique<Impl>()) {}
PageBuilder::~PageBuilder() = default;

void PageBuilder::set_page_spec(const PageSpec& spec) {
    impl_->spec = spec;
}

void PageBuilder::build_pages(const std::vector<std::unique_ptr<TypesetNode>>& vlists) {
    impl_->stored_pages.clear();
    for (const auto& node : vlists) {
        if (!node) continue;
        impl_->stored_pages.push_back(clone_node(*node));
    }
    impl_->pages = static_cast<int>(impl_->stored_pages.size());
}

void PageBuilder::shipout(OutputDriver& driver, ExtensionManager* hooks) {
    if (hooks) hooks->fire_begin_document();
    driver.begin_document("DOMTeX", impl_->spec);
    for (size_t i = 0; i < impl_->stored_pages.size(); ++i) {
        if (hooks) hooks->fire_begin_page(static_cast<int>(i + 1));
        driver.begin_page(static_cast<int>(i + 1));
        driver.output_node(*impl_->stored_pages[i]);
        driver.end_page();
        if (hooks) hooks->fire_end_page(static_cast<int>(i + 1));
    }
    driver.end_document();
    driver.flush();
    if (hooks) hooks->fire_end_document();
}

int PageBuilder::page_count() const { return impl_->pages; }
PageSpec PageBuilder::page_spec() const { return impl_->spec; }

} // namespace quotex
