#ifndef QUOTEX_CORE_HYPHENATION_H
#define QUOTEX_CORE_HYPHENATION_H

#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <memory>

namespace quotex {

class Hyphenator {
public:
    Hyphenator();
    ~Hyphenator();

    // Atomically replace one language's whitespace-separated Liang patterns.
    // Patterns and words are case-sensitive UTF-8; no TeX macros or normalization.
    bool load_patterns(const std::string& language, const std::string& patterns);

    // UTF-8 byte offsets from exceptions, loaded patterns, or an ASCII heuristic
    // when no patterns are installed for the requested language.
    std::vector<int> hyphenate(const std::string& word, const std::string& language = "en");

    // Set hyphenation parameters
    void set_min_left(int n);
    void set_min_right(int n);
    void set_exception(const std::string& word, const std::vector<int>& points);

    // Unicode-aware hyphenation
    void enable_unicode(bool enable);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
