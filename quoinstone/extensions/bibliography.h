#ifndef DOMTEX_EXTENSIONS_BIBLIOGRAPHY_H
#define DOMTEX_EXTENSIONS_BIBLIOGRAPHY_H

#include "extensions.h"
#include <string>
#include <vector>
#include <memory>

namespace domtex {

// BibTeX/BibLaTeX replacement
class BibliographyExtension : public Extension {
public:
    BibliographyExtension();
    ~BibliographyExtension();

    const char* name() const override { return "bibliography"; }
    const char* version() const override { return "0.1.0"; }

    void initialize(Engine& engine) override;
    void shutdown() override;
    void begin_document() override;
    void end_document() override;

    // Load a bibliography database
    bool load_database(const std::string& path);

    // Set citation style (CSL support)
    void set_style(const std::string& style);

    // Cite an entry
    std::string cite(const std::string& key);

    // Generate bibliography
    std::string generate_bibliography();

    // Sort entries
    enum class SortOrder { ByAuthor, ByYear, ByTitle, ByKey };
    void set_sort_order(SortOrder order);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
