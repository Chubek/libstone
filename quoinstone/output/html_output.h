#ifndef QUOTEX_OUTPUT_HTML_OUTPUT_H
#define QUOTEX_OUTPUT_HTML_OUTPUT_H

#include "output_driver.h"
#include <memory>
#include <string>

namespace quotex {

class HTMLOutput : public OutputDriver {
public:
    HTMLOutput();
    ~HTMLOutput();

    void begin_document(const std::string& title, const PageSpec& spec) override;
    void end_document() override;
    void begin_page(int page_number) override;
    void end_page() override;
    void output_node(const TypesetNode& node) override;
    void set_output_path(const std::string& path) override;
    void set_metadata(const std::string& key, const std::string& value) override;
    void flush() override;

    // HTML-specific features
    void set_css_path(const std::string& path);
    void set_template(const std::string& html_template);
    void enable_semantic_tags(bool enable);
    void enable_mathjax(bool enable);
    void enable_responsive(bool enable);

    // XHTML output mode
    void set_xhtml(bool enable);

    const std::string& buffer() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
