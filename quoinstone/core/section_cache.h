#ifndef QUOTEX_CORE_SECTION_CACHE_H
#define QUOTEX_CORE_SECTION_CACHE_H

#include "typesetter.h"

#include <cstddef>
#include <string>
#include <vector>

namespace quotex {

class Parser;
class Tokenizer;

// A snapshot contains only pre-layout fragments for one source file. Missing
// or unusable snapshots are equivalent to an empty cache.
class SectionBuild {
public:
    SectionBuild(const std::string& path, bool latex, bool force_rebuild);

    std::unique_ptr<TypesetNode> build(const std::string& source,
                                      const std::vector<std::size_t>& section_offsets,
                                      Tokenizer& tokenizer, Parser& parser,
                                      Typesetter& typesetter);
    void publish() const;

    std::size_t reused() const { return reused_; }
    std::size_t rebuilt() const { return rebuilt_; }

private:
    std::string directory_;
    std::string key_;
    std::string snapshot_;
    bool force_rebuild_;
    std::size_t reused_ = 0;
    std::size_t rebuilt_ = 0;
};

} // namespace quotex

#endif
