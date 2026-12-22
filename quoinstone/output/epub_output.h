#ifndef DOMTEX_OUTPUT_EPUB_OUTPUT_H
#define DOMTEX_OUTPUT_EPUB_OUTPUT_H

#include "output_driver.h"
#include <memory>
#include <string>

namespace domtex {

class EPUBOutput : public OutputDriver {
public:
    EPUBOutput();
    ~EPUBOutput();

    void begin_document(const std::string& title, const PageSpec& spec) override;
    void end_document() override;
    void begin_page(int page_number) override;
    void end_page() override;
    void output_node(const TypesetNode& node) override;
    void set_output_path(const std::string& path) override;
    void set_metadata(const std::string& key, const std::string& value) override;
    void flush() override;

    // ePUB-specific features
    void set_epub_version(const std::string& version); // "2.0" or "3.0"
    void set_cover_image(const std::string& path);
    void add_chapter(const std::string& title, const std::string& id);
    void set_language(const std::string& lang);
    void set_isbn(const std::string& isbn);
    void set_publisher(const std::string& publisher);
    void set_rights(const std::string& rights);

    const std::string& buffer() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
