#include "host.hpp"
#include "internal.hpp"

#include "PEG.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace {

using Args = std::span<const ccamr::Value>;
using Value = ccamr::Value;
using firestone::lr::Grammar;
using firestone::lr::ParseNode;
using firestone::lr::PEG;
using Expr = firestone::lr::PEGExpression;
using Symbol = firestone::lr::Symbol;

struct PegGrammar {
    std::vector<Symbol> bytes;
    PEG peg;
};

struct MarkupNode {
    std::string tag, text;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<size_t> children;
    size_t parent = SIZE_MAX;
};

struct HostState {
    std::vector<PegGrammar> grammars;
    std::vector<MarkupNode> markup;
};

thread_local tilly_executor_t *g_host = nullptr;

HostState &deck(tilly_executor *executor) {
    if (!executor->host_state) executor->host_state = new HostState();
    return *static_cast<HostState *>(executor->host_state);
}

const std::string &str(Args args, size_t i) {
    if (i >= args.size() || !args[i].as_string())
        throw std::runtime_error("expected a string");
    return *args[i].as_string();
}

size_t index(Args args, size_t i) {
    if (i >= args.size() || !args[i].is_integer())
        throw std::runtime_error("expected a handle");
    return static_cast<size_t>(std::get<int64_t>(args[i].storage()));
}

const ccamr::Table &table(const Value &value) {
    if (auto *result = ccamr::table_of(value)) return *result;
    throw std::runtime_error("expected a PEG expression table");
}

std::string field(const ccamr::Table &record, int64_t i) {
    const auto value = record.raw_get_int(i);
    if (const auto *text = value.as_string()) return *text;
    throw std::runtime_error("expected a PEG expression string");
}

unsigned read_byte(std::string_view &text) {
    if (text.empty()) throw std::runtime_error("truncated PEG literal");
    unsigned char ch = text.front();
    text.remove_prefix(1);
    if (ch != '\\') return ch;
    if (text.empty()) throw std::runtime_error("truncated PEG escape");
    ch = text.front();
    text.remove_prefix(1);
    switch (ch) {
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case 'b': return '\b';
    case 'f': return '\f';
    case 'v': return '\v';
    case '0': return 0;
    case '\\': case '\'': case '"': case '[': case ']': case '-': case '^': return ch;
    case 'x': {
        unsigned value;
        if (text.size() >= 2) {
            const auto end = text.data() + 2;
            const auto result = std::from_chars(text.data(), end, value, 16);
            if (result.ec == std::errc{} && result.ptr == end) {
                text.remove_prefix(2);
                return value;
            }
        }
        throw std::runtime_error("expected two hexadecimal digits in PEG escape");
    }
    default:
        throw std::runtime_error("unsupported PEG escape");
    }
}

Expr byte_class(const std::vector<Symbol> &bytes, std::string_view text) {
    if (!text.starts_with('[') || !text.ends_with(']'))
        throw std::runtime_error("invalid PEG byte class");
    text.remove_prefix(1);
    text.remove_suffix(1);
    const bool invert = text.starts_with('^');
    if (invert) text.remove_prefix(1);
    if (text.empty()) throw std::runtime_error("empty PEG byte class");
    std::array<bool, 256> members{};
    while (!text.empty()) {
        const auto first = read_byte(text);
        auto last = first;
        if (text.size() > 1 && text.starts_with('-')) {
            text.remove_prefix(1);
            last = read_byte(text);
        }
        if (last < first) throw std::runtime_error("reversed PEG byte range");
        for (auto ch = first; ch <= last; ++ch) members[ch] = true;
    }
    std::vector<Symbol> result;
    for (size_t i = 0; i < members.size(); ++i)
        if (members[i] != invert) result.push_back(bytes[i]);
    return Expr::tokenSet(std::move(result));
}

Expr expression(Grammar &grammar, const std::vector<Symbol> &bytes,
                const Value &value, unsigned depth = 0) {
    if (depth > 256) throw std::runtime_error("PEG expression nesting limit exceeded");
    const auto &record = table(value);
    const auto op = field(record, 1);
    if (op == "Ref") return Expr::rule(grammar.nonterminal(field(record, 2)));
    if (op == "Any") return Expr::tokenSet(bytes);
    if (op == "End") return Expr::end();
    if (op == "Class") return byte_class(bytes, field(record, 2));
    if (op == "Literal") {
        const auto literal = field(record, 2);
        std::string_view text(literal);
        std::vector<Expr> tokens;
        while (!text.empty()) tokens.push_back(Expr::token(bytes[read_byte(text)]));
        return Expr::sequence(std::move(tokens));
    }
    if (op == "Choice" || op == "Sequence") {
        const auto children = record.raw_get_int(2);
        std::vector<Expr> parts;
        for (int64_t i = 1;; ++i) {
            const auto child = table(children).raw_get_int(i);
            if (child.is_nil()) break;
            parts.push_back(expression(grammar, bytes, child, depth + 1));
        }
        return op == "Choice" ? Expr::choice(std::move(parts)) : Expr::sequence(std::move(parts));
    }
    auto child = expression(grammar, bytes, record.raw_get_int(2), depth + 1);
    if (op == "Not") return Expr::notPredicate(std::move(child));
    if (op == "Optional") return Expr::optional(std::move(child));
    if (op == "Repeat") return Expr::repeat(std::move(child));
    if (op == "OneOrMore") return Expr::oneOrMore(std::move(child));
    throw std::runtime_error("unknown PEG expression " + op);
}

Value compile_peg(ccamr::State &, Args args, ccamr::Span) {
    const auto &start = str(args, 1);
    const auto &definitions = table(args[0]);
    Grammar grammar;
    std::vector<Symbol> bytes;
    for (size_t byte = 0; byte < 256; ++byte)
        bytes.push_back(grammar.terminal(std::to_string(byte)));
    grammar.setStart(grammar.nonterminal(start));
    PEG::Rules rules;
    for (int64_t i = 1;; ++i) {
        const auto definition = definitions.raw_get_int(i);
        if (definition.is_nil()) break;
        const auto &rule = table(definition);
        const auto name = grammar.nonterminal(field(rule, 1));
        rules.emplace(name, expression(grammar, bytes, rule.raw_get_int(2)));
    }
    auto &grammars = deck(g_host).grammars;
    grammars.push_back({std::move(bytes), PEG(std::move(grammar), std::move(rules), true)});
    return Value(static_cast<int64_t>(grammars.size() - 1));
}

Value parse_peg(ccamr::State &, Args args, ccamr::Span) {
    const auto &[bytes, peg] = deck(g_host).grammars.at(index(args, 0));
    const auto &input = str(args, 1);
    std::vector<Symbol> tokens;
    tokens.reserve(input.size());
    for (unsigned char ch : input) tokens.push_back(bytes[ch]);
    size_t farthest = 0;
    size_t remaining = 1000000;
    const auto tree = peg.parsePrefix(tokens, 0, &farthest, &remaining, 256);
    if (!tree || tree->end != tokens.size())
        return Value("!" + std::to_string(tree ? tree->end : farthest));

    size_t count = 0;
    std::ostringstream out;
    struct Frame {
        const ParseNode &node;
        size_t next, first;
    };
    std::vector<Frame> stack{{*tree, 0, 0}};
    while (!stack.empty()) {
        auto &frame = stack.back();
        const auto &node = frame.node;
        if (frame.next != node.children.size()) {
            const auto &child = node.children[frame.next++];
            if (!peg.grammar().symbols()[child.symbol].terminal)
                stack.push_back({child, 0, count});
            continue;
        }
        out << peg.grammar().symbols()[node.symbol].name << ' ' << node.begin << ' '
            << node.end - node.begin << ' ' << frame.first << '\n';
        ++count;
        stack.pop_back();
    }
    return Value(out.str());
}

void escape_html(std::string &out, std::string_view text) {
    for (char ch : text) {
        switch (ch) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += ch;
        }
    }
}

} // namespace

namespace tilly_host {

void install(ccamr::State &state, tilly_executor *executor) {
    g_host = executor;
    state.register_function("tilly_print", [](ccamr::State &, Args args, ccamr::Span) -> Value {
        std::string line = str(args, 0);
        line.push_back('\n');
        tilly_executor_emit(g_host, {line.data(), line.size()});
        return {};
    });
    state.register_function("file_read", [](ccamr::State &, Args args, ccamr::Span) -> Value {
        const auto &path = str(args, 0);
        std::ifstream in(path, std::ios::binary);
        if (!in) throw std::runtime_error("cannot open " + path);
        std::ostringstream bytes;
        bytes << in.rdbuf();
        if (in.bad()) throw std::runtime_error("cannot read " + path);
        return Value(bytes.str());
    });
    state.register_function("peg_compile", compile_peg);
    state.register_function("peg_parse", parse_peg);
    state.register_function("markup_node", [](ccamr::State &, Args args, ccamr::Span) -> Value {
        auto &markup = deck(g_host).markup;
        markup.push_back({str(args, 0), str(args, 1), {}, {}});
        return Value(static_cast<int64_t>(markup.size() - 1));
    });
    state.register_function("markup_attach", [](ccamr::State &, Args args, ccamr::Span) -> Value {
        auto &markup = deck(g_host).markup;
        const auto parent = index(args, 0), child = index(args, 1);
        auto &node = markup.at(child);
        for (auto ancestor = parent; ancestor != SIZE_MAX; ancestor = markup.at(ancestor).parent)
            if (ancestor == child) throw std::runtime_error("cyclic markup attachment");
        const auto old_parent = node.parent;
        if (old_parent == parent && markup.at(parent).children.back() == child) return {};
        markup.at(parent).children.push_back(child);
        if (old_parent != SIZE_MAX) {
            auto &old_children = markup.at(old_parent).children;
            old_children.erase(std::find(old_children.begin(), old_children.end(), child));
        }
        node.parent = parent;
        return {};
    });
    state.register_function("markup_attr", [](ccamr::State &, Args args, ccamr::Span) -> Value {
        auto &node = deck(g_host).markup.at(index(args, 0));
        const auto &key = str(args, 1);
        if (key.empty() || node.tag == "#text" || node.tag == "#document")
            throw std::runtime_error("invalid markup attribute");
        for (auto &[name, value] : node.attributes) {
            if (name == key) {
                value = str(args, 2);
                return {};
            }
        }
        node.attributes.emplace_back(key, str(args, 2));
        return {};
    });
    state.register_function("markup_html", [](ccamr::State &, Args args, ccamr::Span) -> Value {
        return Value(take_markup(g_host, index(args, 0)));
    });
}

std::string take_markup(tilly_executor *executor, size_t root) {
    auto &markup = deck(executor).markup;
    std::string out;
    const auto render = [&](auto &self, size_t id, unsigned depth) -> void {
        if (depth > 1024) throw std::runtime_error("markup nesting limit exceeded");
        const auto &node = markup.at(id);
        if (node.tag == "#text") {
            escape_html(out, node.text);
            return;
        }
        const bool element = node.tag != "#document";
        if (element) {
            out += '<' + node.tag;
            for (const auto &[key, value] : node.attributes) {
                out += ' ' + key + "=\"";
                escape_html(out, value);
                out += '"';
            }
            out += '>';
        }
        for (size_t child : node.children) self(self, child, depth + 1);
        if (element) out += "</" + node.tag + '>';
    };
    if (!markup.empty()) render(render, root, 0);
    markup.clear();
    return out;
}

} // namespace tilly_host

extern "C" void tilly_host_release(void *state) {
    delete static_cast<HostState *>(state);
}
