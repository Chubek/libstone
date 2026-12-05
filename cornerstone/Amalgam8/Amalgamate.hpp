#pragma once

#include "Contracts.hpp"

#include <cstdint>
#include <fstream>

namespace am8 {

struct AmalgamateOptions {
    std::vector<fs::path> include_roots;  // Ordered -I directories.
    std::set<std::string, std::less<>> external;  // Exact include operands.
    std::optional<fs::path> output_path;          // Protect known input headers from overwrite.
    std::size_t input_bytes = 16 * 1024 * 1024;   // Unique files, total.
    std::size_t output_bytes = 64 * 1024 * 1024;
    std::size_t include_depth = 128;
};

namespace amalgamation_detail {

struct Edit {
    enum class Kind { include, once };
    Kind kind{};
    std::size_t begin{}, end{}, line{};
    bool quoted{};
    std::string name, comments;
};

struct Header {
    std::string source;
    std::size_t start{};
    std::vector<Edit> edits;
    std::string once_guard;
};

inline bool horizontal(char c) {
    return c == ' ' || c == '\t' || c == '\v' || c == '\f';
}

inline std::string_view trim(std::string_view text) {
    while (!text.empty() && horizontal(text.front())) text.remove_prefix(1);
    while (!text.empty() && horizontal(text.back())) text.remove_suffix(1);
    return text;
}

struct Directive {
    std::size_t hash{}, operand{};
    std::string_view name;
};

inline Directive directive(std::string_view line) {
    std::size_t i = 0;
    while (i < line.size() && horizontal(line[i])) ++i;
    const auto hash = i;
    if (i < line.size() && line[i] == '#') ++i;
    else if (line.substr(i).starts_with("%:")) i += 2;
    else return {};
    while (i < line.size() && horizontal(line[i])) ++i;
    const auto start = i;
    if (i < line.size() && letter(line[i])) {
        ++i;
        while (i < line.size() && (letter(line[i]) || digit(line[i]))) ++i;
    }
    const auto name = line.substr(start, i - start);
    while (i < line.size() && horizontal(line[i])) ++i;
    return {hash, i, name};
}

inline std::size_t newline_width(std::string_view text, std::size_t i) {
    if (i >= text.size()) return 0;
    if (text[i] == '\n') return 1;
    if (text[i] != '\r') return 0;
    return i + 1 < text.size() && text[i + 1] == '\n' ? 2 : 1;
}

// Remove line splices and normalize newlines for recognition only. The actual
// output is assembled from slices of the original bytes, not this view.
class Scan {
    Header& header_;
    Span location_;
    std::string logical_, visible_;
    std::vector<std::size_t> offsets_, line_starts_{0}, visible_offsets_;
    std::vector<std::pair<std::size_t, std::size_t>> comments_;
    struct Conditional { bool saw_else{}; };
    std::vector<Conditional> conditional_;
    bool seen_code_{}, checked_include_operand_{};

    std::size_t line_of(std::size_t logical_offset) const {
        return static_cast<std::size_t>(std::upper_bound(line_starts_.begin(),
            line_starts_.end(), offsets_[logical_offset]) - line_starts_.begin());
    }

    [[noreturn]] void error(std::size_t line, std::string message) const {
        auto where = location_;
        where.line = line;
        fail(where, std::move(message));
    }

    void phase_two() {
        const auto text = std::string_view(header_.source);
        std::size_t line = 1;
        for (std::size_t i = header_.start; i < text.size();) {
            if (text[i] == '\0') error(line, "NUL in header");
            if (text[i] == '?' && i + 2 < text.size() && text[i + 1] == '?' &&
                std::string_view("=/'()!<>-").find(text[i + 2]) != std::string_view::npos)
                error(line, "trigraphs are not supported by header amalgamation");
            if (text[i] == '\\') {
                auto p = i + 1;
                while (p < text.size() && horizontal(text[p])) ++p;
                if (const auto width = newline_width(text, p)) {
                    i = p + width;
                    if (i == text.size()) error(line, "line splice reaches end of header");
                    ++line;
                    line_starts_.push_back(i);
                    continue;
                }
            }
            offsets_.push_back(i);
            if (const auto width = newline_width(text, i)) {
                logical_.push_back('\n');
                i += width;
                ++line;
                line_starts_.push_back(i);
            } else {
                logical_.push_back(text[i++]);
            }
        }
        if (!logical_.empty() && trim(logical_).ends_with('\\'))
            error(line, "trailing backslash can splice across an inlined header");
        offsets_.push_back(text.size());
    }

    void add(std::size_t i, char c) {
        visible_.push_back(c);
        visible_offsets_.push_back(i);
    }

    void add(std::size_t first, std::size_t end) {
        for (auto i = first; i < end; ++i) add(i, logical_[i]);
    }

    void edit(Edit::Kind kind, std::size_t from, std::size_t last,
              bool quoted = false, std::string name = {}) {
        const auto start = visible_offsets_[from];
        const auto end = offsets_[visible_offsets_[last]] + 1;
        Edit edit{kind, offsets_[start], end, line_of(start), quoted,
                  std::move(name), {}};
        for (const auto& [a,b] : comments_) {
            if (a >= edit.begin && b <= edit.end) {
                edit.comments.append(header_.source, a, b-a);
                edit.comments.push_back('\n');
            }
        }
        header_.edits.push_back(std::move(edit));
    }

    void finish_line() {
        const auto d = directive(visible_);
        const auto active = trim(visible_);
        if (!d.name.empty()) {
            const auto arg = trim(std::string_view(visible_).substr(d.operand));
            const auto line = line_of(visible_offsets_[d.hash]);
            if (d.name == "include") {
                if (arg.empty() || (arg.front() != '"' && arg.front() != '<'))
                    error(line, "macro-computed #include is not supported");
                const bool quoted = arg.front() == '"';
                const auto end = arg.find(quoted ? '"' : '>', 1);
                if (end == std::string_view::npos || end == 1 || !trim(arg.substr(end + 1)).empty())
                    error(line, "expected exactly one literal header in #include");
                const auto name = arg.substr(1, end - 1);
                if (name.find('\\') != std::string_view::npos)
                    error(line, "backslashes in header names are not supported");
                edit(Edit::Kind::include, d.hash, d.operand + end, quoted, std::string(name));
            } else if (d.name == "include_next" || d.name == "import" || d.name == "embed") {
                error(line, "unsupported preprocessor directive #" + std::string(d.name));
            } else if (d.name == "line") {
                error(line, "#line changes source identity and is not supported");
            } else if (d.name == "pragma") {
                const auto begins_word = [](std::string_view text, std::string_view word) {
                    return text.starts_with(word) &&
                        (text.size() == word.size() ||
                         (!letter(text[word.size()]) && !digit(text[word.size()])));
                };
                if (begins_word(arg, "once")) {
                    if (arg != "once") error(line, "extra tokens after #pragma once");
                    if (seen_code_ || !conditional_.empty())
                        error(line, "#pragma once must be the first directive or token in its header");
                    edit(Edit::Kind::once, d.hash, d.operand + arg.size() - 1);
                } else if (begins_word(arg, "GCC") || begins_word(arg, "clang")) {
                    const auto space = arg.find_first_of(" \t\v\f");
                    const auto sub = space == std::string_view::npos ? std::string_view{} : trim(arg.substr(space));
                    if (begins_word(sub, "system_header") || begins_word(sub, "dependency"))
                        error(line, "#pragma " + std::string(arg) + " is source-file-sensitive");
                }
            } else if (d.name == "if" || d.name == "ifdef" || d.name == "ifndef") {
                conditional_.push_back({});
            } else if (d.name == "else" || d.name == "elif" ||
                       d.name == "elifdef" || d.name == "elifndef") {
                if (conditional_.empty() || conditional_.back().saw_else)
                    error(line, "unmatched #" + std::string(d.name));
                if (d.name == "else") conditional_.back().saw_else = true;
            } else if (d.name == "endif") {
                if (conditional_.empty()) error(line, "unmatched #endif");
                conditional_.pop_back();
            }
        } else if (!active.empty() && active.front() == '#' && active.size() > 1 &&
                   digit(trim(active.substr(1)).front())) {
            error(line_of(visible_offsets_.front()), "preprocessor line markers are not supported");
        }
        seen_code_ = seen_code_ || !active.empty();
        visible_.clear();
        visible_offsets_.clear();
        comments_.clear();
        checked_include_operand_ = false;
    }

    static bool raw_prefix(std::string_view id) {
        return id == "R" || id == "u8R" || id == "uR" || id == "UR" || id == "LR";
    }

    std::size_t consume_raw(std::size_t quote) const {
        // C++ reverts splicing and newline translation inside the quotes.
        const std::string_view source(header_.source);
        const auto start = offsets_[quote] + 1;
        const auto open = source.find('(', start);
        if (open == std::string_view::npos || open - start > 16)
            error(line_of(quote), "malformed C++ raw string delimiter");
        const auto delimiter = source.substr(start, open - start);
        for (const auto c : delimiter)
            if (horizontal(c) || c == ')' || c == '\\' || c == '\r' || c == '\n')
                error(line_of(quote), "malformed C++ raw string delimiter");
        const auto marker = ")" + std::string(delimiter) + "\"";
        const auto close = source.find(marker, open + 1);
        if (close == std::string_view::npos)
            error(line_of(quote), "unterminated C++ raw string");
        const auto after = close + marker.size();
        return static_cast<std::size_t>(
            std::lower_bound(offsets_.begin() + quote, offsets_.end(), after) - offsets_.begin());
    }

public:
    Scan(Header& header, const fs::path& path) : header_(header), location_{path.string()} {}

    void run() {
        phase_two();
        for (std::size_t i = 0; i < logical_.size();) {
            const auto c = logical_[i];
            const std::string_view rest(logical_.data() + i, logical_.size() - i);
            if (c == '\n') { finish_line(); ++i; continue; }
            if (rest.starts_with("//")) {
                while (i < logical_.size() && logical_[i] != '\n') ++i;
                continue;
            }
            if (rest.starts_with("/*")) {
                const auto end = logical_.find("*/", i + 2);
                if (end == std::string::npos) error(line_of(i), "unterminated block comment");
                comments_.emplace_back(offsets_[i], offsets_[end + 1] + 1);
                add(i, ' ');
                i = end + 2;
                continue;
            }
            if ((c == '<' || c == '"') && !checked_include_operand_) {
                checked_include_operand_ = true;
                const auto d = directive(visible_);
                if (d.name == "include" && d.operand == visible_.size()) {
                    // In an include operand, slashes and quotes have header-name
                    // token semantics rather than ordinary C token semantics.
                    const auto end = rest.find(c == '<' ? '>' : '"', 1);
                    const auto nl = rest.find('\n');
                    if (end == std::string_view::npos || end > nl)
                        error(line_of(i), "unterminated literal header name");
                    add(i, i + end + 1);
                    i += end + 1;
                    continue;
                }
            }
            if (letter(c)) {
                auto end = i + 1;
                while (end < logical_.size() && (letter(logical_[end]) || digit(logical_[end]))) ++end;
                const auto id = rest.substr(0, end - i);
                if (id == "__FILE__" || id == "__FILE_NAME__" || id == "__LINE__" ||
                    id == "__INCLUDE_LEVEL__" || id == "__TIMESTAMP__" ||
                    id == "__has_include" || id == "__has_include_next" ||
                    id == "__has_embed" || id == "_Pragma" || id == "__pragma")
                    error(line_of(i), "source-sensitive construct " + std::string(id) +
                          " is not supported by header amalgamation");
                if (id.starts_with("AMALGAM8_ONCE_"))
                    error(line_of(i), "identifier prefix AMALGAM8_ONCE_ is reserved");
                if (end < logical_.size() && logical_[end] == '"' && raw_prefix(id)) {
                    add(i, 'X');  // One non-trivia token; contents cannot be directives.
                    i = consume_raw(end);
                } else {
                    add(i, end);
                    i = end;
                }
                continue;
            }
            if (digit(c) || (c == '.' && i + 1 < logical_.size() && digit(logical_[i + 1]))) {
                auto end = i + 1;
                while (end < logical_.size()) {
                    const auto n = logical_[end];
                    if (letter(n) || digit(n) || n == '.' ||
                        ((n == '+' || n == '-') && std::string_view("eEpP").find(logical_[end-1]) != std::string_view::npos) ||
                        (n == '\'' && end + 1 < logical_.size() &&
                         (letter(logical_[end+1]) || digit(logical_[end+1])))) ++end;
                    else break;
                }
                add(i, end);
                i = end;
                continue;
            }
            if (c == '"' || c == '\'') {
                auto end = i + 1;
                for (; end < logical_.size() && logical_[end] != '\n'; ++end) {
                    if (logical_[end] == c) break;
                    if (logical_[end] == '\\' && end + 1 < logical_.size()) ++end;
                }
                if (end == logical_.size() || logical_[end] != c)
                    error(line_of(i), "unterminated quoted literal");
                add(i, end + 1);
                i = end + 1;
                continue;
            }
            add(i++, c);
        }
        finish_line();
        if (!conditional_.empty())
            error(line_starts_.size(), "unterminated preprocessor conditional");
    }
};

inline bool inside(const fs::path& path, const fs::path& root) {
    const auto [r,p] = std::mismatch(root.begin(), root.end(), path.begin(), path.end());
    (void)p;
    return r == root.end();
}

inline std::string guard_for(std::string_view identity, std::string_view contents) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char c : identity) hash = (hash ^ c) * 1099511628211ULL;
    hash = (hash ^ 0) * 1099511628211ULL;
    for (const unsigned char c : contents) hash = (hash ^ c) * 1099511628211ULL;
    std::string name = "AMALGAM8_ONCE_0000000000000000";
    for (std::size_t i = name.size(); i > name.size()-16; hash >>= 4)
        name[--i] = "0123456789ABCDEF"[hash & 15];
    return name;
}

class Bundle {
    const AmalgamateOptions& options_;
    fs::path entry_root_;
    std::vector<fs::path> roots_;
    std::map<fs::path, Header> headers_;
    std::map<std::string, fs::path> guards_;
    std::vector<fs::path> active_;
    std::size_t input_bytes_{};
    std::string output_;

    void append(std::string_view bytes, const Span& at) {
        if (bytes.size() > options_.output_bytes - output_.size())
            fail(at, "amalgamated header exceeds output limit");
        output_.append(bytes);
    }

    void protect_output(const fs::path& input, const Span& at) const {
        std::error_code ec;
        if (options_.output_path && fs::equivalent(input, *options_.output_path, ec)) {
            fail(at, "output must not overwrite an input header: " + input.string());
        }
    }

    std::optional<fs::path> resolve(const fs::path& from, const Edit& edit, const Span& at) {
        const fs::path wanted(edit.name);
        auto search = roots_;
        if (edit.quoted) search.insert(search.begin(), from.parent_path());
        if (options_.external.contains(edit.name)) {
            if (options_.output_path) {
                if (wanted.is_absolute()) protect_output(wanted, at);
                else for (const auto& directory : search) protect_output(directory / wanted, at);
                if (edit.quoted && !wanted.is_absolute()) {
                    std::error_code ec;
                    const auto output = fs::absolute(*options_.output_path, ec);
                    if (!ec && (output.parent_path() / wanted).lexically_normal() == output.lexically_normal())
                        fail(at, "output would shadow a retained quoted include: " + edit.name);
                }
            }
            return {};
        }
        if (wanted.is_absolute() || wanted.has_root_name())
            fail(at, "absolute header names require an explicit external rule");
        for (const auto& directory : search) {
            const auto candidate = directory / wanted;
            std::error_code ec;
            const auto status = fs::status(candidate, ec);
            if (ec == std::errc::no_such_file_or_directory || ec == std::errc::not_a_directory ||
                (!ec && !fs::exists(status))) continue;
            if (ec || !fs::is_regular_file(status))
                fail(at, "cannot use include '" + edit.name + "' from " + directory.string());
            auto canonical = fs::canonical(candidate, ec);
            if (ec || canonical != candidate.lexically_normal())
                fail(at, "symlinked include paths are not supported: " + edit.name);
            if (!inside(canonical, entry_root_) &&
                std::none_of(roots_.begin(), roots_.end(), [&](const auto& root) { return inside(canonical, root); }))
                fail(at, "include escapes the entry directory and declared include roots: " + edit.name);
            return canonical;
        }
        if (edit.quoted)
            fail(at, "quoted include not found: " + edit.name + " (declare it external to retain it)");
        return {};
    }

    std::string relative_identity(const fs::path& path) const {
        if (inside(path, entry_root_)) return "entry/" + path.lexically_relative(entry_root_).generic_string();
        for (std::size_t i = 0; i < roots_.size(); ++i)
            if (inside(path, roots_[i]))
                return "root" + std::to_string(i) + "/" + path.lexically_relative(roots_[i]).generic_string();
        throw Error("amalgamation internal error: header has no include root");
    }

    const Header& read(const fs::path& path, const Span& at) {
        if (const auto previous = headers_.find(path); previous != headers_.end())
            return previous->second;
        protect_output(path, at);
        std::error_code ec;
        const auto size = fs::file_size(path, ec);
        if (ec || size > options_.input_bytes - input_bytes_ ||
            size >= static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()))
            fail(at, "cannot read header within input limit: " + path.string());
        Header header;
        header.source.resize(static_cast<std::size_t>(size) + 1);
        std::ifstream in(path, std::ios::binary);
        in.read(header.source.data(), static_cast<std::streamsize>(header.source.size()));
        if (in.bad() || in.gcount() != static_cast<std::streamsize>(size))
            fail(at, "header changed or could not be read: " + path.string());
        header.source.resize(static_cast<std::size_t>(size));
        input_bytes_ += header.source.size();
        if (header.source.starts_with("\xEF\xBB\xBF")) header.start = 3;
        Scan(header, path).run();
        for (const auto& edit : header.edits) {
            if (edit.kind != Edit::Kind::once) continue;
            header.once_guard = guard_for(relative_identity(path), header.source);
            if (!guards_.emplace(header.once_guard, path).second)
                fail(at, "generated #pragma once guards collide");
        }
        return headers_.emplace(path, std::move(header)).first->second;
    }

    void emit(const fs::path& path, const Span& at) {
        const auto& header = read(path, at);
        const auto repeated = std::find(active_.rbegin(), active_.rend(), path);
        if (repeated != active_.rend()) {
            // A leading once guard is already set along any execution that
            // reaches this back edge. A cycle through such a header can
            // expand ordinary nodes again, stopping at that guarded edge.
            if (!header.once_guard.empty()) return;
            if (std::none_of(active_.rbegin(), repeated, [&](const auto& frame) {
                    return !headers_.at(frame).once_guard.empty();
                })) {
                std::string cycle;
                for (const auto& frame : active_) cycle += relative_identity(frame) + " -> ";
                fail(at, "include cycle: " + cycle + relative_identity(path));
            }
        }
        if (active_.size() >= options_.include_depth) fail(at, "include depth limit exceeded");
        active_.push_back(path);
        if (!header.once_guard.empty()) {
            append("#ifndef " + header.once_guard + "\n#define " + header.once_guard + "\n", at);
        }
        const std::string_view source(header.source);
        auto prev = header.start;
        for (const auto& edit : header.edits) {
            const Span here{path.string(), edit.begin, edit.end, edit.line, 1};
            const auto child = edit.kind == Edit::Kind::include ? resolve(path, edit, here) : std::nullopt;
            if (edit.kind != Edit::Kind::once && !child) continue;
            append(source.substr(prev, edit.begin - prev), here);
            append("\n", here); // terminate the directive's leading trivia
            append(edit.comments, here);
            if (child) emit(*child, here);
            prev = edit.end; // retain trailing trivia and its original newline
        }
        append(source.substr(prev), at);
        if (!source.empty() && source.back() != '\n' && source.back() != '\r') append("\n", at);
        if (!header.once_guard.empty()) append("#endif /* " + header.once_guard + " */\n", at);
        active_.pop_back();
    }

public:
    explicit Bundle(const AmalgamateOptions& options) : options_(options) {}

    std::string run(const fs::path& entry) {
        std::error_code ec;
        const auto absolute = fs::absolute(entry, ec);
        if (ec) throw Error("cannot locate entry header: " + entry.string());
        const auto path = fs::canonical(absolute, ec);
        if (ec || !fs::is_regular_file(path, ec))
            throw Error("cannot open entry header: " + entry.string());
        if (path != absolute.lexically_normal())
            throw Error("symlinked entry paths are not supported: " + entry.string());
        entry_root_ = path.parent_path();
        for (const auto& root : options_.include_roots) {
            const auto resolved = fs::canonical(root, ec);
            if (ec || !fs::is_directory(resolved, ec))
                throw Error("cannot locate include root: " + root.string());
            roots_.push_back(resolved);
        }
        emit(path, Span{path.string()});
        return std::move(output_);
    }
};

} // namespace amalgamation_detail

inline std::string amalgamate_header(const fs::path& entry, const AmalgamateOptions& options = {}) {
    return amalgamation_detail::Bundle(options).run(entry);
}

} // namespace am8
