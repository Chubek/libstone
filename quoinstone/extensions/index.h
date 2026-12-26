#ifndef QUOTEX_EXTENSIONS_INDEX_H
#define QUOTEX_EXTENSIONS_INDEX_H

#include "extensions.h"
#include <string>
#include <vector>
#include <memory>

namespace quotex {

// Automatic index generation
class IndexExtension : public Extension {
public:
    IndexExtension();
    ~IndexExtension();

    const char* name() const override { return "index"; }
    const char* version() const override { return "0.1.0"; }

    void initialize(Engine& engine) override;
    void shutdown() override;
    void begin_document() override;
    void end_document() override;

    // Add an index entry
    void add_entry(const std::string& term, const std::string& location,
                   const std::string& subterm = "");

    // Generate the index
    // Shared semantic entry order for document-tree consumers.
    std::vector<std::pair<std::string,std::string>> sorted_entries() const;
    std::string generate_index();

    // Configuration
    void set_columns(int n);
    void set_heading(const std::string& heading);
    void set_letter_groups(bool enable);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
