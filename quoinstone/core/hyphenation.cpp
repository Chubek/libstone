#include "hyphenation.h"
#include <cctype>
#include <algorithm>

namespace domtex {

struct Hyphenator::Impl {
    int min_left = 2;
    int min_right = 3;
    bool unicode_enabled = true;
    std::unordered_map<std::string, std::vector<int>> exceptions;
};

Hyphenator::Hyphenator() : impl_(std::make_unique<Impl>()) {}
Hyphenator::~Hyphenator() = default;

bool Hyphenator::load_patterns(const std::string& language, const std::string& patterns) {
    if (language.empty() || patterns.empty()) return false;
    for (unsigned char c : patterns)
        if (!(std::isalpha(c) || std::isdigit(c) || std::isspace(c) || c == '.'))
            return false;
    return true;
}

std::vector<int> Hyphenator::hyphenate(const std::string& word, const std::string& language) {
    (void)language;
    if (word.empty()) return {};
    // Check exceptions first
    auto it = impl_->exceptions.find(word);
    if (it != impl_->exceptions.end()) return it->second;

    std::vector<int> points;
    const int left = std::max(0, impl_->min_left);
    const int right = std::max(0, impl_->min_right);
    for (int i = left; i < static_cast<int>(word.size()) - right; ++i) {
        auto left = static_cast<unsigned char>(word[i - 1]);
        auto right = static_cast<unsigned char>(word[i]);
        auto vowel = [](unsigned char c) {
            switch (std::tolower(c)) {
                case 'a': case 'e': case 'i': case 'o': case 'u': case 'y':
                    return true;
                default:
                    return false;
            }
        };
        if (vowel(left) != vowel(right)) points.push_back(i);
    }
    return points;
}

void Hyphenator::set_min_left(int n) { impl_->min_left = n; }
void Hyphenator::set_min_right(int n) { impl_->min_right = n; }

void Hyphenator::set_exception(const std::string& word, const std::vector<int>& points) {
    impl_->exceptions[word] = points;
}

void Hyphenator::enable_unicode(bool enable) { impl_->unicode_enabled = enable; }

} // namespace domtex
