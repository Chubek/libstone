#include "Sexpr.hpp"

#include <cctype>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace sleighsel {
namespace {

constexpr int kMaxDepth = 200;

std::string lowerAscii(const std::string &text) {
    std::string out = text;
    for (char &character : out) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return out;
}

bool isSpace(char character) {
    return std::isspace(static_cast<unsigned char>(character)) != 0;
}

bool isDelimiter(char character) {
    return isSpace(character) || character == '(' || character == ')' ||
           character == '"' || character == '=' || character == ';';
}

bool parseInteger(const std::string &text, long long &value) {
    if (text.empty()) {
        return false;
    }
    std::size_t index = 0;
    bool negative = false;
    if (text[index] == '+' || text[index] == '-') {
        negative = text[index] == '-';
        ++index;
    }
    if (index >= text.size()) {
        return false;
    }
    int base = 10;
    if (text.size() > index + 2 && text[index] == '0' &&
        (text[index + 1] == 'x' || text[index + 1] == 'X')) {
        base = 16;
        index += 2;
    } else if (text.size() > index + 2 && text[index] == '0' &&
               (text[index + 1] == 'b' || text[index + 1] == 'B')) {
        base = 2;
        index += 2;
    } else if (text.size() > index + 2 && text[index] == '0' &&
               (text[index + 1] == 'o' || text[index + 1] == 'O')) {
        base = 8;
        index += 2;
    }
    if (index >= text.size()) {
        return false;
    }
    unsigned long long magnitude = 0;
    for (; index < text.size(); ++index) {
        const char character = text[index];
        int digit = -1;
        if (character >= '0' && character <= '9') {
            digit = character - '0';
        } else if (character >= 'a' && character <= 'f') {
            digit = character - 'a' + 10;
        } else if (character >= 'A' && character <= 'F') {
            digit = character - 'A' + 10;
        }
        if (digit < 0 || digit >= base) {
            return false;
        }
        magnitude = magnitude * static_cast<unsigned>(base) +
                    static_cast<unsigned>(digit);
    }
    const unsigned long long limit =
        static_cast<unsigned long long>(std::numeric_limits<long long>::max());
    if (negative) {
        if (magnitude > limit + 1ULL) {
            return false;
        }
        if (magnitude == limit + 1ULL) {
            value = std::numeric_limits<long long>::min();
        } else {
            value = -static_cast<long long>(magnitude);
        }
    } else {
        if (magnitude > limit) {
            return false;
        }
        value = static_cast<long long>(magnitude);
    }
    return true;
}

std::string escapeString(const std::string &text) {
    std::string out;
    out.reserve(text.size() + 2);
    for (char character : text) {
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(character) < 0x20) {
                out += '?';
            } else {
                out += character;
            }
            break;
        }
    }
    return out;
}

void printInto(const NodePtr &node, std::string &out) {
    if (!node) {
        out += "()";
        return;
    }
    switch (node->kind) {
    case NodeKind::Var:
        out += '$';
        out += node->text;
        return;
    case NodeKind::Int:
        out += std::to_string(node->value);
        return;
    case NodeKind::Str:
        out += '"';
        out += escapeString(node->text);
        out += '"';
        return;
    case NodeKind::Op:
        break;
    }
    if (node->kids.empty()) {
        out += node->text;
        return;
    }
    out += '(';
    out += node->text;
    for (const NodePtr &kid : node->kids) {
        out += ' ';
        printInto(kid, out);
    }
    out += ')';
}

bool sameNode(const NodePtr &left, const NodePtr &right) {
    if (!left || !right) {
        return left == right;
    }
    if (left->kind != right->kind) {
        return false;
    }
    switch (left->kind) {
    case NodeKind::Var:
        return left->text == right->text;
    case NodeKind::Int:
        return left->value == right->value;
    case NodeKind::Str:
        return left->text == right->text;
    case NodeKind::Op:
        break;
    }
    if (normalizeOp(left->text) != normalizeOp(right->text)) {
        return false;
    }
    if (left->kids.size() != right->kids.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left->kids.size(); ++index) {
        if (!sameNode(left->kids[index], right->kids[index])) {
            return false;
        }
    }
    return true;
}

struct Token {
    enum class Kind { End, Open, Close, Atom, String, Equals };
    Kind kind = Kind::End;
    std::string text;
};

bool lexAll(const std::string &text, std::vector<Token> &out,
            std::string &error) {
    std::size_t index = 0;
    while (index < text.size()) {
        const char character = text[index];
        if (isSpace(character)) {
            ++index;
            continue;
        }
        if (character == ';') {
            while (index < text.size() && text[index] != '\n') {
                ++index;
            }
            continue;
        }
        if (character == '(') {
            out.push_back({Token::Kind::Open, "("});
            ++index;
            continue;
        }
        if (character == ')') {
            out.push_back({Token::Kind::Close, ")"});
            ++index;
            continue;
        }
        if (character == '=') {
            out.push_back({Token::Kind::Equals, "="});
            ++index;
            continue;
        }
        if (character == '"') {
            ++index;
            std::string value;
            bool closed = false;
            while (index < text.size()) {
                const char inner = text[index++];
                if (inner == '"') {
                    closed = true;
                    break;
                }
                if (inner != '\\') {
                    value += inner;
                    continue;
                }
                if (index >= text.size()) {
                    break;
                }
                const char escape = text[index++];
                switch (escape) {
                case 'n':
                    value += '\n';
                    break;
                case 'r':
                    value += '\r';
                    break;
                case 't':
                    value += '\t';
                    break;
                case '0':
                    value += '\0';
                    break;
                case '\\':
                    value += '\\';
                    break;
                case '"':
                    value += '"';
                    break;
                default:
                    value += escape;
                    break;
                }
            }
            if (!closed) {
                error = "unterminated string literal";
                return false;
            }
            out.push_back({Token::Kind::String, value});
            continue;
        }
        std::string atom;
        while (index < text.size() && !isDelimiter(text[index])) {
            atom += text[index++];
        }
        if (atom.empty()) {
            error = std::string("unexpected character '") + character + "'";
            return false;
        }
        out.push_back({Token::Kind::Atom, atom});
    }
    out.push_back({Token::Kind::End, ""});
    return true;
}

class Parser {
public:
    Parser(const std::vector<Token> &tokens) : tokens_(tokens) {}

    bool parseAll(std::vector<NodePtr> &forms, std::string &error) {
        while (peek().kind != Token::Kind::End) {
            if (peek().kind == Token::Kind::Close) {
                error = "unexpected ')'";
                return false;
            }
            NodePtr form;
            if (!parseNode(form, error)) {
                return false;
            }
            forms.push_back(form);
        }
        return true;
    }

    bool parseNode(NodePtr &out, std::string &error) {
        if (depth_ >= kMaxDepth) {
            error = "S-expression nests too deeply";
            return false;
        }
        ++depth_;
        const bool ok = parseNodeInner(out, error);
        --depth_;
        return ok;
    }

private:
    const Token &peek(std::size_t ahead = 0) const {
        const std::size_t index = position_ + ahead;
        return index < tokens_.size() ? tokens_[index] : tokens_.back();
    }

    void advance() {
        if (position_ + 1 < tokens_.size()) {
            ++position_;
        }
    }

    bool parseNodeInner(NodePtr &out, std::string &error) {
        const Token &token = peek();
        switch (token.kind) {
        case Token::Kind::Open: {
            advance();
            std::vector<NodePtr> kids;
            while (true) {
                const Token &next = peek();
                if (next.kind == Token::Kind::End) {
                    error = "unterminated list: missing ')'";
                    return false;
                }
                if (next.kind == Token::Kind::Close) {
                    advance();
                    break;
                }
                if (next.kind == Token::Kind::Equals) {
                    error = "unexpected '=' in list";
                    return false;
                }
                if (next.kind == Token::Kind::Atom &&
                    peek(1).kind == Token::Kind::Equals) {
                    const std::string key = next.text;
                    advance(); // atom
                    advance(); // equals
                    if (peek().kind == Token::Kind::Close ||
                        peek().kind == Token::Kind::End) {
                        error = "missing value for attribute '" + key + "'";
                        return false;
                    }
                    NodePtr value;
                    if (!parseNode(value, error)) {
                        return false;
                    }
                    kids.push_back(makeOp("@key", {makeStr(key), value}));
                    continue;
                }
                NodePtr kid;
                if (!parseNode(kid, error)) {
                    return false;
                }
                kids.push_back(kid);
            }
            if (kids.empty()) {
                error = "empty list '()'";
                return false;
            }
            const NodePtr &head = kids.front();
            if (!head || head->kind != NodeKind::Op ||
                head->text == "@key") {
                error = "list must start with an operator name";
                return false;
            }
            out = makeOp(head->text,
                         std::vector<NodePtr>(kids.begin() + 1, kids.end()));
            return true;
        }
        case Token::Kind::Atom: {
            advance();
            if (!token.text.empty() && token.text[0] == '$') {
                if (token.text.size() == 1) {
                    error = "empty variable name '$'";
                    return false;
                }
                out = makeVar(token.text.substr(1));
                return true;
            }
            long long value = 0;
            if (parseInteger(token.text, value)) {
                out = makeInt(value);
                return true;
            }
            out = makeOp(token.text);
            return true;
        }
        case Token::Kind::String:
            advance();
            out = makeStr(token.text);
            return true;
        case Token::Kind::Close:
            error = "unexpected ')'";
            return false;
        case Token::Kind::Equals:
            error = "unexpected '='";
            return false;
        default:
            error = "unexpected end of input";
            return false;
        }
    }

    const std::vector<Token> &tokens_;
    std::size_t position_ = 0;
    int depth_ = 0;
};

} // namespace

NodePtr makeOp(const std::string &name, const std::vector<NodePtr> &kids) {
    auto node = std::make_shared<Node>();
    node->kind = NodeKind::Op;
    node->text = name;
    node->kids = kids;
    return node;
}

NodePtr makeVar(const std::string &name) {
    auto node = std::make_shared<Node>();
    node->kind = NodeKind::Var;
    node->text = name;
    return node;
}

NodePtr makeInt(long long value) {
    auto node = std::make_shared<Node>();
    node->kind = NodeKind::Int;
    node->value = value;
    return node;
}

NodePtr makeStr(const std::string &value) {
    auto node = std::make_shared<Node>();
    node->kind = NodeKind::Str;
    node->text = value;
    return node;
}

const char *nodeKindName(NodeKind kind) {
    switch (kind) {
    case NodeKind::Op:
        return "operator";
    case NodeKind::Var:
        return "variable";
    case NodeKind::Int:
        return "integer";
    case NodeKind::Str:
        return "string";
    }
    return "node";
}

std::string printNode(const NodePtr &node) {
    std::string out;
    printInto(node, out);
    return out;
}

bool sameTree(const NodePtr &left, const NodePtr &right) {
    return sameNode(left, right);
}

std::string normalizeOp(const std::string &name) {
    std::string key = name;
    if (!key.empty() && key[0] == ':') {
        key.erase(key.begin());
    }
    key = lowerAscii(key);
    static const std::pair<const char *, const char *> aliases[] = {
        {"add", "+"},   {"sub", "-"},   {"mul", "*"},   {"div", "/"},
        {"rem", "%"},   {"mod", "%"},   {"and", "&"},   {"or", "|"},
        {"xor", "^"},   {"not", "~"},   {"neg", "-"},   {"shl", "<<"},
        {"sal", "<<"},  {"shr", ">>"},  {"lshr", ">>"}, {"sar", ">>"},
        {"eq", "=="},   {"ne", "!="},   {"lt", "<"},    {"le", "<="},
        {"gt", ">"},    {"ge", ">="},   {"+%", "+"},    {"-%", "-"},
        {"*%", "*"},    {"band", "&"},  {"bor", "|"},   {"bxor", "^"},
        {"sll", "<<"},  {"srl", ">>"},  {"sra", ">>"},
    };
    for (const auto &entry : aliases) {
        if (key == entry.first) {
            return entry.second;
        }
    }
    return key;
}

bool isConstantNode(const NodePtr &node, long long &value) {
    if (!node) {
        return false;
    }
    if (node->kind == NodeKind::Int) {
        value = node->value;
        return true;
    }
    if (node->kind == NodeKind::Op && node->kids.size() == 1 &&
        normalizeOp(node->text) == "const") {
        const NodePtr &argument = node->kids[0];
        if (argument && argument->kind == NodeKind::Int) {
            value = argument->value;
            return true;
        }
    }
    return false;
}

ParseResult parseSexpr(const std::string &text) {
    ParseResult result;
    std::vector<Token> tokens;
    std::string error;
    if (!lexAll(text, tokens, error)) {
        result.error = error;
        return result;
    }
    Parser parser(tokens);
    if (!parser.parseAll(result.forms, error)) {
        result.error = error;
        return result;
    }
    result.ok = true;
    return result;
}

NodePtr substitute(
    const NodePtr &node,
    const std::vector<std::pair<std::string, NodePtr>> &bindings) {
    if (!node) {
        return node;
    }
    if (node->kind == NodeKind::Var) {
        for (const auto &entry : bindings) {
            if (entry.first == node->text) {
                return entry.second;
            }
        }
        return node;
    }
    if (node->kids.empty()) {
        return node;
    }
    std::vector<NodePtr> kids;
    kids.reserve(node->kids.size());
    for (const NodePtr &kid : node->kids) {
        kids.push_back(substitute(kid, bindings));
    }
    return makeOp(node->text, kids);
}

} // namespace sleighsel
