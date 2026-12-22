#ifndef QUOTEX_OUTPUT_PDF_OUTPUT_H
#define QUOTEX_OUTPUT_PDF_OUTPUT_H

#include "output_driver.h"
#include <memory>

namespace quotex {

class PDFOutput : public OutputDriver {
public:
    PDFOutput();
    ~PDFOutput();

    void begin_document(const std::string& title, const PageSpec& spec) override;
    void end_document() override;
    void begin_page(int page_number) override;
    void end_page() override;
    void output_node(const TypesetNode& node) override;
    void set_output_path(const std::string& path) override;
    void set_metadata(const std::string& key, const std::string& value) override;
    void flush() override;

    // PDF-specific features
    void set_compression(int level);
    void add_annotation(const std::string& type, const std::string& rect,
                        const std::string& content);
    void add_bookmark(const std::string& title, int page, int level);
    void set_pdf_version(const std::string& version);

    // Tagged PDF support
    void enable_tagged_pdf(bool enable);

    // PDF/A support
    void enable_pdf_a(bool enable);

    const std::string& buffer() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
