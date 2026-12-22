#include "tokenizer.h"
#include "../../third_party/utf8proc/utf8proc.h"

namespace quotex {

struct Tokenizer::Impl {
    std::string source;
    size_t pos = 0;
    int line = 1;
    int col = 1;
    CatCode cat_codes[256] = {};
    bool default_cat_codes = true;
    std::optional<Token> peeked;
};

Tokenizer::Tokenizer() : impl_(std::make_unique<Impl>()) {
    // Initialize default category codes (plain TeX)
    for (int i = 0; i < 256; ++i) {
        impl_->cat_codes[i] = CatCode::Other;
    }
    // Letters
    for (int i = 'A'; i <= 'Z'; ++i) impl_->cat_codes[i] = CatCode::Letter;
    for (int i = 'a'; i <= 'z'; ++i) impl_->cat_codes[i] = CatCode::Letter;
    // Special characters
    impl_->cat_codes['\\'] = CatCode::Escape;
    impl_->cat_codes['{'] = CatCode::BeginGroup;
    impl_->cat_codes['}'] = CatCode::EndGroup;
    impl_->cat_codes['$'] = CatCode::MathShift;
    impl_->cat_codes['&'] = CatCode::AlignmentTab;
    impl_->cat_codes['\n'] = CatCode::EndOfLine;
    impl_->cat_codes['#'] = CatCode::Parameter;
    impl_->cat_codes['^'] = CatCode::Superscript;
    impl_->cat_codes['_'] = CatCode::Subscript;
    impl_->cat_codes['~'] = CatCode::Active;
    impl_->cat_codes['%'] = CatCode::Comment;
    impl_->cat_codes[' '] = CatCode::Space;
    impl_->cat_codes['\t'] = CatCode::Space;
    impl_->cat_codes['\r'] = CatCode::Space;
    impl_->cat_codes[0] = CatCode::Ignored;
    impl_->cat_codes[0x7F] = CatCode::Invalid;
}
Tokenizer::~Tokenizer() = default;

void Tokenizer::set_input(const std::string& source) {
    impl_->source = source;
    impl_->pos = 0;
    impl_->line = 1;
    impl_->col = 1;
    impl_->peeked.reset();
}

Token Tokenizer::next_token() {
    if (impl_->peeked.has_value()) {
        auto token = *impl_->peeked;
        impl_->peeked.reset();
        return token;
    }

    auto eof = Token{CatCode::Invalid, 0, {}};
    while (impl_->pos < impl_->source.size()) {
        unsigned char c = static_cast<unsigned char>(impl_->source[impl_->pos]);
        if (c >= 128) {
            utf8proc_int32_t cp = 0;
            auto n = utf8proc_iterate(
                reinterpret_cast<const utf8proc_uint8_t*>(impl_->source.data() + impl_->pos),
                static_cast<utf8proc_ssize_t>(impl_->source.size() - impl_->pos), &cp);
            if (n < 0) {
                ++impl_->pos;
                ++impl_->col;
                return {CatCode::Invalid, c, {}};
            }
            impl_->pos += static_cast<size_t>(n);
            ++impl_->col;
            return {CatCode::Other, static_cast<uint32_t>(cp), {}};
        }
        auto code = impl_->cat_codes[c];

        if (code == CatCode::Comment) {
            while (impl_->pos < impl_->source.size()) {
                char ch = impl_->source[impl_->pos++];
                if (ch == '\n') {
                    ++impl_->line;
                    impl_->col = 1;
                    break;
                } else ++impl_->col;
            }
            continue;
        }

        ++impl_->pos;
        if (c == '\n') {
            ++impl_->line;
            impl_->col = 1;
        } else {
            ++impl_->col;
        }

        if (code == CatCode::Ignored) continue;
        if (code == CatCode::Space) return {CatCode::Space, c, {}};
        if (code == CatCode::EndOfLine) return {CatCode::EndOfLine, c, {}};
        if (code == CatCode::Escape) {
            std::string name;
            if (impl_->pos < impl_->source.size()) {
                while (impl_->pos < impl_->source.size()) {
                    unsigned char nc = static_cast<unsigned char>(impl_->source[impl_->pos]);
                    if (impl_->cat_codes[nc] != CatCode::Letter) break;
                    name.push_back(static_cast<char>(nc));
                    ++impl_->pos;
                    ++impl_->col;
                }
                if (name.empty()) {
                    char ch = impl_->source[impl_->pos++];
                    ++impl_->col;
                    name.push_back(ch);
                    return {CatCode::Escape, static_cast<uint32_t>(static_cast<unsigned char>(ch)), name};
                }
            }
            return {CatCode::Escape, 0, name};
        }
        if (code == CatCode::Invalid) return {CatCode::Invalid, c, {}};
        return {code, c, {}};
    }

    return eof;
}

Token Tokenizer::peek_token() {
    if (!impl_->peeked.has_value()) impl_->peeked = next_token();
    return *impl_->peeked;
}

int Tokenizer::line_number() const { return impl_->line; }
int Tokenizer::column() const { return impl_->col; }

void Tokenizer::set_cat_code(uint32_t ch, CatCode code) {
    if (ch < 256 && impl_->cat_codes[ch] != code) {
        impl_->cat_codes[ch] = code;
        impl_->default_cat_codes = false;
    }
}

bool Tokenizer::uses_default_cat_codes() const { return impl_->default_cat_codes; }

CatCode Tokenizer::cat_code(uint32_t ch) const {
    if (ch < 256) return impl_->cat_codes[ch];
    return CatCode::Other;
}

} // namespace quotex
