#include "section_cache.h"
#include "parser.h"
#include "tokenizer.h"

#include <lmdb++.h>
#include <utf8proc.h>

#include <bit>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string_view>
#include <unordered_map>

namespace quotex {
namespace {

constexpr std::size_t max_source_size = 512 * 1024;
constexpr std::size_t max_snapshot_size = 12 * 1024 * 1024;
constexpr unsigned max_group_depth = 32;

// LMDB requires that one process never open the same environment twice at
// once. Keep the environment and transactions scoped to storage operations.
std::mutex cache_mutex;

bool ascii_letter(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

std::vector<std::string_view> split_sections(
    std::string_view source, const std::vector<std::size_t>& heading_offsets) {
    if (source.empty() || source.size() > max_source_size) return {};

    std::vector<std::size_t> headings, paragraphs;
    auto heading = heading_offsets.begin();
    unsigned depth = 0;
    bool after_newline = false;
    for (std::size_t pos = 0; pos < source.size();) {
        while (heading != heading_offsets.end() && *heading < pos) ++heading;
        if (depth == 0 && heading != heading_offsets.end() && *heading == pos)
            headings.push_back(pos);

        const auto c = static_cast<unsigned char>(source[pos]);
        if (c == '\n') {
            ++pos;
            if (depth == 0 && after_newline && pos < source.size() && source[pos] != '\n')
                paragraphs.push_back(pos);
            after_newline = true;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r') {
            ++pos;
            continue;
        }
        after_newline = false;
        if (c == '%') {
            const auto end = source.find('\n', pos);
            pos = end == std::string_view::npos ? source.size() : end + 1;
            continue;
        }
        if (c >= 128) {
            utf8proc_int32_t codepoint;
            const auto length = utf8proc_iterate(
                reinterpret_cast<const utf8proc_uint8_t*>(source.data() + pos),
                static_cast<utf8proc_ssize_t>(source.size() - pos), &codepoint);
            if (length <= 0) return {};
            pos += static_cast<std::size_t>(length);
            continue;
        }
        if (c == '\\') {
            const auto command_start = pos++;
            while (pos < source.size() && ascii_letter(source[pos])) ++pos;
            const auto command = source.substr(command_start, pos - command_start);
            if (command != "\\chapter" && command != "\\section" &&
                command != "\\subsection") return {};
            if (depth == 0) headings.push_back(command_start);
            continue;
        }
        if (c == '{' && ++depth > max_group_depth) return {};
        if (c == '}') {
            if (depth == 0) return {};
            --depth;
        }
        // Only accept syntax whose parsing and pre-layout conversion have
        // no effects outside the fragment. Leave everything else to Engine.
        if (c < ' ' || c == 127 || c == '$' || c == '&' ||
            c == '#' || c == '^' || c == '_' || c == '~') return {};
        ++pos;
    }
    if (depth != 0) return {};
    // When no headings survive preprocessing, use balanced paragraph breaks.
    auto& boundaries = headings.empty() ? paragraphs : headings;
    boundaries.push_back(source.size());
    std::vector<std::string_view> sections;
    std::size_t start = 0;
    for (const auto end : boundaries) {
        if (end > start) sections.push_back(source.substr(start, end - start));
        start = end;
    }
    return sections;
}

void append_uint(std::string& out, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        out.push_back(static_cast<char>(value >> shift));
}

bool read_uint(std::string_view& in, std::uint32_t& value) {
    if (in.size() < 4) return false;
    value = 0;
    for (unsigned i = 0; i < 4; ++i)
        value |= static_cast<std::uint32_t>(static_cast<unsigned char>(in[i])) << (8 * i);
    in.remove_prefix(4);
    return true;
}

void append_field(std::string& out, std::string_view value) {
    append_uint(out, static_cast<std::uint32_t>(value.size()));
    out += value;
}

bool read_field(std::string_view& in, std::string_view& value) {
    std::uint32_t length;
    if (!read_uint(in, length) || length > in.size()) return false;
    value = in.substr(0, length);
    in.remove_prefix(length);
    return true;
}

// Detect accidental corruption of the LMDB value, including length fields.
std::uint32_t checksum(std::string_view bytes) {
    std::uint32_t value = 2166136261u;
    for (unsigned char byte : bytes) {
        value ^= byte;
        value *= 16777619u;
    }
    return value;
}

void encode_node(const TypesetNode& node, std::string& out) {
    out.push_back(static_cast<char>(node.type));
    append_uint(out, std::bit_cast<std::uint32_t>(node.value));
    append_field(out, node.text);
    append_uint(out, static_cast<std::uint32_t>(node.children.size()));
    for (const auto& child : node.children) encode_node(*child, out);
}

std::unique_ptr<TypesetNode> decode_node(std::string_view& in, unsigned depth) {
    if (in.empty() || depth > max_group_depth + 1) return {};
    const auto type = static_cast<unsigned char>(in.front());
    in.remove_prefix(1);
    std::uint32_t value, count;
    std::string_view text;
    if (type > static_cast<unsigned>(NodeType::Dir) || !read_uint(in, value) ||
        !read_field(in, text) || !read_uint(in, count) || count > in.size() / 13) return {};

    auto node = std::make_unique<TypesetNode>();
    node->type = static_cast<NodeType>(type);
    node->text = text;
    node->value = std::bit_cast<std::int32_t>(value);
    for (std::uint32_t i = 0; i < count; ++i) {
        auto child = decode_node(in, depth + 1);
        if (!child) return {};
        node->children.push_back(std::move(child));
    }
    return node;
}

using Fragments = std::unordered_map<std::string_view, std::string_view>;

Fragments read_fragments(std::string_view snapshot) {
    std::uint32_t expected;
    if (!read_uint(snapshot, expected) || checksum(snapshot) != expected) return {};

    Fragments fragments;
    while (!snapshot.empty()) {
        std::string_view source, nodes;
        if (!read_field(snapshot, source) || !read_field(snapshot, nodes) ||
            source.empty() || nodes.empty()) return {};
        fragments.emplace(source, nodes);
    }
    return fragments;
}

std::string read_snapshot(const std::string& directory, const std::string& key) {
    if (directory.empty()) return {};
    std::lock_guard lock(cache_mutex);
    try {
        auto env = lmdb::env::create();
        env.open(directory.c_str(), MDB_RDONLY);
        auto txn = lmdb::txn::begin(env.handle(), nullptr, MDB_RDONLY);
        auto db = lmdb::dbi::open(txn.handle());
        lmdb::val key_value(key.data(), key.size()), value;
        if (db.get(txn.handle(), key_value, value) && value.size() <= max_snapshot_size)
            return std::string(value.data<const char>(), value.size());
    } catch (const lmdb::error&) {
        // The build must also work without a usable cache.
    }
    return {};
}

} // namespace

SectionBuild::SectionBuild(const std::string& path, bool latex, bool force_rebuild)
    : force_rebuild_(force_rebuild) {
    if (path.empty()) return;
    std::error_code ec;
    auto canonical = std::filesystem::canonical(path, ec);
    if (ec) return;
    // Include the frontend and fragment ABI in the key; records store exact
    // prepared bytes, so neither mtimes nor hash collisions can cause hits.
    key_ = QUOTEX_FRAGMENT_ABI;
    key_ += latex ? ":latex:" : ":tex:";
    key_ += canonical.string();
    if (key_.size() > 511) return; // LMDB's default maximum key size.

    const char* cache_home = std::getenv("XDG_CACHE_HOME");
    std::filesystem::path base = cache_home ? cache_home : "";
    if (!base.is_absolute()) {
        const char* home = std::getenv("HOME");
        if (!home || !std::filesystem::path(home).is_absolute()) return;
        base = std::filesystem::path(home) / ".cache";
    }
    directory_ = (base / "quoinstone" / "sections-v1").string();
}

std::unique_ptr<TypesetNode> SectionBuild::build(
    const std::string& source, const std::vector<std::size_t>& section_offsets,
    Tokenizer& tokenizer, Parser& parser, Typesetter& typesetter) {
    if (directory_.empty() || !tokenizer.uses_default_cat_codes()) return {};
    const auto sections = split_sections(source, section_offsets);
    if (sections.empty()) return {};

    const auto old_snapshot = force_rebuild_ ? std::string{} : read_snapshot(directory_, key_);
    const auto cached = read_fragments(old_snapshot);
    auto document = std::make_unique<TypesetNode>();
    document->type = NodeType::VList;
    document->text = "document";
    std::string body;
    for (const auto section : sections) {
        auto found = cached.find(section);
        std::string_view encoded;
        std::unique_ptr<TypesetNode> fragment;
        if (found != cached.end()) {
            auto input = found->second;
            fragment = decode_node(input, 0);
            if (!input.empty() || (fragment && (fragment->type != NodeType::VList ||
                                                fragment->text != "document"))) fragment.reset();
            if (fragment) {
                encoded = found->second;
                ++reused_;
            }
        }
        std::string fresh;
        if (!fragment) {
            tokenizer.set_input(std::string(section));
            const auto ast = parser.parse();
            if (!ast) return {};
            fragment = typesetter.typeset_fragment(*ast);
            encode_node(*fragment, fresh);
            encoded = fresh;
            ++rebuilt_;
        }
        for (auto& child : fragment->children) document->children.push_back(std::move(child));
        append_field(body, section);
        append_field(body, encoded);
    }
    if (body.size() + 4 <= max_snapshot_size &&
        (old_snapshot.size() < 4 || body != std::string_view(old_snapshot).substr(4) ||
         cached.empty())) {
        append_uint(snapshot_, checksum(body));
        snapshot_ += body;
    }
    return document;
}

void SectionBuild::publish() const {
    if (snapshot_.empty()) return;
    std::lock_guard lock(cache_mutex);
    std::error_code ec;
    std::filesystem::create_directories(directory_, ec);
    if (ec) return;
    try {
        auto env = lmdb::env::create();
        env.set_mapsize(128 * 1024 * 1024);
        env.open(directory_.c_str(), 0, 0600);
        auto txn = lmdb::txn::begin(env.handle());
        auto db = lmdb::dbi::open(txn.handle());
        lmdb::val key_value(key_.data(), key_.size()), value(snapshot_.data(), snapshot_.size());
        db.put(txn.handle(), key_value, value);
        txn.commit();
    } catch (const lmdb::error&) {
        // On failed transactions LMDB retains the previous committed value.
    }
}

} // namespace quotex
