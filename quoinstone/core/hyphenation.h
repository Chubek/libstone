#ifndef DOMTEX_CORE_HYPHENATION_H
#define DOMTEX_CORE_HYPHENATION_H

#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <memory>

namespace domtex {

class Hyphenator {
public:
    Hyphenator();
    ~Hyphenator();

    // Load hyphenation patterns for a language
    bool load_patterns(const std::string& language, const std::string& patterns);

    // Find hyphenation points in a word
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

} // namespace domtex

#endif
