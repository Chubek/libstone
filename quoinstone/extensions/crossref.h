#ifndef QUOTEX_EXTENSIONS_CROSSREF_H
#define QUOTEX_EXTENSIONS_CROSSREF_H

#include "extensions.h"
#include <string>
#include <memory>
#include <vector>

namespace quotex {

// Enhanced label/ref system with forward references
class CrossrefExtension : public Extension {
public:
    CrossrefExtension();
    ~CrossrefExtension();

    const char* name() const override { return "crossref"; }
    const char* version() const override { return "0.1.0"; }

    void initialize(Engine& engine) override;
    void shutdown() override;
    void begin_document() override;
    void end_document() override;

    // Label management
    void define_label(const std::string& name, const std::string& value);
    std::string resolve_label(const std::string& name) const;

    // Reference types
    std::string ref(const std::string& label);
    std::string pageref(const std::string& label);
    std::string nameref(const std::string& label);

    // Automatic table of contents
    void add_toc_entry(const std::string& title, int level, int page);
    std::string generate_toc();

    // List of figures/tables
    std::string generate_lof();
    std::string generate_lot();

    // Multi-pass support for forward references
    void set_aux_file(const std::string& path);
    void write_aux_file();
    void read_aux_file();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
