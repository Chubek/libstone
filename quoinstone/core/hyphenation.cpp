#include "hyphenation.h"
#include "../../millstone/kernels/mulib-hyphen.h"
#include <cctype>
#include <algorithm>
#include <sstream>

namespace quotex {

struct Hyphenator::Impl {
    int min_left = 2;
    int min_right = 3;
    bool unicode_enabled = true;
    std::unordered_map<std::string, std::vector<int>> exceptions;
    using Model = std::unique_ptr<mulib_hyphen_t, decltype(&mulib_hyphen_destroy)>;
    std::unordered_map<std::string, Model> languages;
};

Hyphenator::Hyphenator() : impl_(std::make_unique<Impl>()) {}
Hyphenator::~Hyphenator() = default;

bool Hyphenator::load_patterns(const std::string& language, const std::string& patterns) {
    if (language.empty() || patterns.find('\0') != std::string::npos) return false;
    Impl::Model model(mulib_hyphen_create(MULIB_CACHE_HATTRIE), &mulib_hyphen_destroy);
    if (!model) return false;
    std::istringstream input(patterns);
    std::string pattern;
    bool any = false;
    while (input >> pattern) {
        if (pattern.find_first_of("\\{}%/=") != std::string::npos ||
            mulib_hyphen_add_pattern(model.get(), pattern.c_str()) != MULIB_HYPHEN_OK)
            return false;
        any = true;
    }
    if (!any) return false;
    impl_->languages.insert_or_assign(language, std::move(model));
    return true;
}

std::vector<int> Hyphenator::hyphenate(const std::string& word, const std::string& language) {
    if (word.empty()) return {};
    // Check exceptions first
    auto it = impl_->exceptions.find(word);
    if (it != impl_->exceptions.end()) return it->second;
    if (word.find('\0') != std::string::npos) return {};
    if (!impl_->unicode_enabled)
        for (unsigned char c : word)
            if (c >= 128) return {};

    auto model = impl_->languages.find(language);
    if (model != impl_->languages.end()) {
        auto* rules = mulib_hyphen_conventions(model->second.get());
        if (mulib_orhoconv_set_minima(rules, std::max(0, impl_->min_left),
                                      std::max(0, impl_->min_right)) != 0)
            return {};
        mulib_hyphen_result_t result{};
        if (mulib_hyphenate(model->second.get(), word.c_str(), MULIB_HYPHEN_LIANG,
                            &result) != MULIB_HYPHEN_OK)
            return {};
        std::vector<int> points;
        for (size_t i = 0; i < result.count; ++i)
            points.push_back(static_cast<int>(result.offsets[i]));
        mulib_hyphen_result_free(&result);
        return points;
    }
    for (unsigned char c : word)
        if (c >= 128) return {};

    std::vector<int> points;
    const int left = std::max(0, impl_->min_left);
    const int right = std::max(0, impl_->min_right);
    for (int i = std::max(1, left); i < static_cast<int>(word.size()) && i <= static_cast<int>(word.size()) - right; ++i) {
        auto left = static_cast<unsigned char>(word[i - 1]);
        auto right = static_cast<unsigned char>(word[i]);
        if (left >= 128 || right >= 128) continue;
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

} // namespace quotex
