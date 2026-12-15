#ifndef DOMTEX_OUTPUT_OUTPUT_DRIVER_H
#define DOMTEX_OUTPUT_OUTPUT_DRIVER_H

#include <string>
#include <memory>
#include <vector>
#include <cstdint>

namespace domtex {

struct TypesetNode;
struct PageSpec;

// Abstract base for all output formats
class OutputDriver {
public:
    virtual ~OutputDriver() = default;

    // Begin/end document
    virtual void begin_document(const std::string& title, const PageSpec& spec) = 0;
    virtual void end_document() = 0;

    // Begin/end page
    virtual void begin_page(int page_number) = 0;
    virtual void end_page() = 0;

    // Output a typeset node
    virtual void output_node(const TypesetNode& node) = 0;

    // Set output path
    virtual void set_output_path(const std::string& path) = 0;

    // Metadata
    virtual void set_metadata(const std::string& key, const std::string& value) = 0;

    // Streaming output support
    virtual void flush() = 0;
};

} // namespace domtex

#endif
