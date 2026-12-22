#ifndef DOMTEX_CORE_PAGE_BUILDER_H
#define DOMTEX_CORE_PAGE_BUILDER_H

#include <memory>
#include <vector>
#include <cstdint>

namespace domtex {

struct TypesetNode;
class OutputDriver;
class ExtensionManager;

// Page dimensions (in scaled points)
struct PageSpec {
    int32_t width = 0;
    int32_t height = 0;
    int32_t left_margin = 0;
    int32_t right_margin = 0;
    int32_t top_margin = 0;
    int32_t bottom_margin = 0;
};

class PageBuilder {
public:
    PageBuilder();
    ~PageBuilder();

    // Set page specification
    void set_page_spec(const PageSpec& spec);

    // Build pages from finished vlists
    void build_pages(const std::vector<std::unique_ptr<TypesetNode>>& vlists);

    // Fire output to the driver
    void shipout(OutputDriver& driver, ExtensionManager* hooks = nullptr);

    // Page count
    int page_count() const;

    // Current page dimensions
    PageSpec page_spec() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
