// Text assembler for the SLEIGH companion.
//
// The assembler uses the parsed constructor model from SleighAst.hpp.  It
// matches newline-separated assembly against constructor display shapes,
// resolves display operands to pattern operands, and encodes the bit pattern
// into fixed-width tokens.  It deliberately does not evaluate p-code, expand
// macros, or relocate branch targets; those limits are documented in
// docs/sleigh-assembly.md.
#include "SleighApi.h"

#include "SleighInternal.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sleigh {
namespace {

const char *const kAssemblyFile = "input.s";

// ---------------------------------------------------------------------------
// Small text helpers
// ---------------------------------------------------------------------------

std::string trim(const std::string &text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string lowerCopy(const std::string &text) {
    std::string result = text;
    for (char &character : result) {
        character = static_cast<char>(
            std::tolower(static_cast<unsigned char>(character)));
    }
    return result;
}

bool equalsIgnoreCase(const std::string &a, const std::string &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool startsWithIgnoreCase(const std::string &text, const std::string &prefix) {
    if (prefix.size() > text.size()) {
        return false;
    }
    return equalsIgnoreCase(text.substr(0, prefix.size()), prefix);
}

std::string joinStrings(const std::vector<std::string> &items,
                        const std::string &separator) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) {
            out += separator;
        }
        out += items[i];
    }
    return out;
}

// ---------------------------------------------------------------------------
// JSON emission
// ---------------------------------------------------------------------------

void writeJsonString(std::string &out, const std::string &value) {
    out.push_back('"');
    for (unsigned char byte : value) {
        switch (byte) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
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
            if (byte < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof(buffer), "\\u%04x", byte);
                out += buffer;
            } else {
                out.push_back(static_cast<char>(byte));
            }
            break;
        }
    }
    out.push_back('"');
}

std::string hexString(const std::vector<unsigned char> &bytes) {
    static const char digits[] = "0123456789abcdef";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (unsigned char byte : bytes) {
        out.push_back(digits[(byte >> 4) & 0xf]);
        out.push_back(digits[byte & 0xf]);
    }
    return out;
}

void writeJsonNumberArray(std::string &out,
                          const std::vector<unsigned char> &bytes) {
    out.push_back('[');
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        if (i != 0) {
            out += ", ";
        }
        out += std::to_string(static_cast<unsigned int>(bytes[i]));
    }
    out.push_back(']');
}

// ---------------------------------------------------------------------------
// Assembly tokenizer
// ---------------------------------------------------------------------------

struct LexToken {
    enum class Kind { Identifier, Number, String, Punct };
    Kind kind = Kind::Punct;
    std::string text;
};

bool isIdentifierStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_' ||
           c == '.';
}

bool isIdentifierChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' ||
           c == '.' || c == '$' || c == '?';
}

bool isDigitChar(char c) {
    return std::isdigit(static_cast<unsigned char>(c)) != 0;
}

bool isHexDigitChar(char c) {
    return std::isxdigit(static_cast<unsigned char>(c)) != 0;
}

// Reads a run of digits/letters that starts at a digit or at a `$`.  The
// parser validates the base later so malformed numbers still produce a
// useful token.
std::string readNumberText(const std::string &text, std::size_t &index) {
    const std::size_t begin = index;
    if (text[index] == '$') {
        ++index;
        while (index < text.size() && isHexDigitChar(text[index])) {
            ++index;
        }
        return text.substr(begin, index - begin);
    }
    while (index < text.size() &&
           (std::isalnum(static_cast<unsigned char>(text[index])) != 0 ||
            text[index] == '_' || text[index] == '.')) {
        ++index;
    }
    return text.substr(begin, index - begin);
}

// Tokenizes constructor display text or one assembly line.  Whitespace is
// never significant.  Quoted strings become a single String token whose
// `text` has the quotes removed.
bool lexText(const std::string &text, bool isAssembly,
             std::vector<LexToken> &out, std::string &error) {
    out.clear();
    error.clear();
    std::size_t index = 0;
    while (index < text.size()) {
        const char c = text[index];
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            ++index;
            continue;
        }
        if (c == '"' || c == '\'') {
            const char quote = c;
            ++index;
            std::string value;
            bool closed = false;
            while (index < text.size()) {
                const char ch = text[index++];
                if (ch == quote) {
                    closed = true;
                    break;
                }
                if (ch == '\\' && index < text.size()) {
                    const char escape = text[index++];
                    switch (escape) {
                    case 'n':
                        value.push_back('\n');
                        break;
                    case 'r':
                        value.push_back('\r');
                        break;
                    case 't':
                        value.push_back('\t');
                        break;
                    default:
                        value.push_back(escape);
                        break;
                    }
                    continue;
                }
                value.push_back(ch);
            }
            if (!closed) {
                if (isAssembly) {
                    error = std::string("unterminated string literal");
                    return false;
                }
                value += quote;
            }
            LexToken token;
            token.kind = LexToken::Kind::String;
            token.text = value;
            out.push_back(std::move(token));
            continue;
        }
        if (isDigitChar(c) || c == '$') {
            LexToken token;
            token.kind = LexToken::Kind::Number;
            token.text = readNumberText(text, index);
            out.push_back(std::move(token));
            continue;
        }
        if ((c == '+' || c == '-') && index + 1 < text.size() &&
            isDigitChar(text[index + 1])) {
            const char sign = c;
            ++index;
            const std::string digits = readNumberText(text, index);
            LexToken token;
            token.kind = LexToken::Kind::Number;
            token.text = std::string(1, sign) + digits;
            out.push_back(std::move(token));
            continue;
        }
        if (isIdentifierStart(c)) {
            const std::size_t begin = index;
            ++index;
            while (index < text.size() && isIdentifierChar(text[index])) {
                ++index;
            }
            LexToken token;
            token.kind = LexToken::Kind::Identifier;
            token.text = text.substr(begin, index - begin);
            out.push_back(std::move(token));
            continue;
        }
        // Punctuation, including punctuation that display text uses as a
        // literal (`#`, `^`, commas, parentheses and brackets).
        static const std::string punctuation =
            ",()[]{}#^+-*/&|~!=<>:;@\\%";
        if (punctuation.find(c) != std::string::npos) {
            LexToken token;
            token.kind = LexToken::Kind::Punct;
            token.text = std::string(1, c);
            out.push_back(std::move(token));
            ++index;
            continue;
        }
        if (isAssembly) {
            error = std::string("unexpected character '") + c + "'";
            return false;
        }
        LexToken token;
        token.kind = LexToken::Kind::Punct;
        token.text = std::string(1, c);
        out.push_back(std::move(token));
        ++index;
    }
    if (isAssembly) {
        std::vector<char> stack;
        for (const LexToken &token : out) {
            if (token.kind != LexToken::Kind::Punct) {
                continue;
            }
            const char c = token.text.empty() ? '\0' : token.text[0];
            if (c == '(' || c == '[' || c == '{') {
                stack.push_back(c);
            } else if (c == ')' || c == ']' || c == '}') {
                const char expected = c == ')' ? '(' : (c == ']' ? '[' : '{');
                if (stack.empty() || stack.back() != expected) {
                    error = std::string("unbalanced '") + c + "'";
                    return false;
                }
                stack.pop_back();
            }
        }
        if (!stack.empty()) {
            error = std::string("unbalanced '") + stack.back() + "'";
            return false;
        }
    }
    return true;
}

std::string joinTokens(const std::vector<LexToken> &tokens, std::size_t begin,
                       std::size_t end) {
    std::string out;
    for (std::size_t i = begin; i < end && i < tokens.size(); ++i) {
        if (!out.empty()) {
            out.push_back(' ');
        }
        if (tokens[i].kind == LexToken::Kind::String) {
            out.push_back('"');
            out += tokens[i].text;
            out.push_back('"');
        } else {
            out += tokens[i].text;
        }
    }
    return out;
}

// ---------------------------------------------------------------------------
// Integer literals
// ---------------------------------------------------------------------------

// Parses decimal, 0x/0X hex, 0b/0B binary, 0o octal and `$` hex, with an
// optional leading sign and an optional `#` immediate prefix.  Values are
// limited to the signed 64-bit range; larger fields are rejected explicitly.
bool parseIntegerLiteral(const std::string &raw, long long &out,
                         std::string &error) {
    std::string text = trim(raw);
    if (!text.empty() && text[0] == '#') {
        text = trim(text.substr(1));
    }
    bool negative = false;
    std::size_t index = 0;
    if (index < text.size() && (text[index] == '+' || text[index] == '-')) {
        negative = text[index] == '-';
        ++index;
    }
    unsigned long long base = 10;
    if (index < text.size() && text[index] == '$') {
        base = 16;
        ++index;
    } else if (index + 1 < text.size() && text[index] == '0' &&
               (text[index + 1] == 'x' || text[index + 1] == 'X')) {
        base = 16;
        index += 2;
    } else if (index + 1 < text.size() && text[index] == '0' &&
               (text[index + 1] == 'b' || text[index + 1] == 'B')) {
        base = 2;
        index += 2;
    } else if (index + 1 < text.size() && text[index] == '0' &&
               (text[index + 1] == 'o' || text[index + 1] == 'O')) {
        base = 8;
        index += 2;
    }
    if (index >= text.size()) {
        error = "'" + raw + "' is not an integer";
        return false;
    }
    unsigned long long magnitude = 0;
    bool any = false;
    for (; index < text.size(); ++index) {
        const char c = text[index];
        if (c == '_') {
            continue;
        }
        unsigned digit = 0;
        if (c >= '0' && c <= '9') {
            digit = static_cast<unsigned>(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = static_cast<unsigned>(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = static_cast<unsigned>(c - 'A' + 10);
        } else {
            error = "'" + raw + "' is not an integer";
            return false;
        }
        if (digit >= base) {
            error = "'" + raw + "' has a digit outside its base";
            return false;
        }
        any = true;
        if (magnitude >
            (std::numeric_limits<unsigned long long>::max() - digit) / base) {
            error = "integer '" + raw + "' is too large";
            return false;
        }
        magnitude = magnitude * base + digit;
    }
    if (!any) {
        error = "'" + raw + "' is not an integer";
        return false;
    }
    const unsigned long long limit =
        static_cast<unsigned long long>(std::numeric_limits<long long>::max());
    if (negative) {
        if (magnitude > limit + 1ULL) {
            error = "integer '" + raw + "' is out of range";
            return false;
        }
        if (magnitude == limit + 1ULL) {
            out = std::numeric_limits<long long>::min();
        } else {
            out = -static_cast<long long>(magnitude);
        }
    } else {
        if (magnitude > limit) {
            error = "integer '" + raw +
                    "' exceeds the assembler's signed 64-bit limit";
            return false;
        }
        out = static_cast<long long>(magnitude);
    }
    return true;
}

bool isSignedField(const FieldDef &field) {
    for (const std::string &attribute : field.attributes) {
        if (lowerCopy(attribute) == "signed") {
            return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// Token values
// ---------------------------------------------------------------------------

struct TokenSlot {
    const TokenDef *definition = nullptr;
    std::vector<unsigned char> value;  // little-endian container, bit 0 = LSB
    std::vector<unsigned char> mask;
};

void initializeSlot(TokenSlot &slot, const TokenDef &definition) {
    slot.definition = &definition;
    const std::size_t bytes =
        static_cast<std::size_t>((definition.size + 7) / 8);
    slot.value.assign(bytes, 0);
    slot.mask.assign(bytes, 0);
}

bool setSlotBit(TokenSlot &slot, long long bit, int bitValue,
                std::string &error) {
    if (bit < 0) {
        error = "negative bit position in encoding";
        return false;
    }
    const std::size_t byte = static_cast<std::size_t>(bit / 8);
    if (byte >= slot.value.size()) {
        error = "field bit position exceeds the token width";
        return false;
    }
    const unsigned char mask =
        static_cast<unsigned char>(1u << (static_cast<unsigned>(bit) % 8u));
    if ((slot.mask[byte] & mask) != 0) {
        const int existing = (slot.value[byte] & mask) != 0 ? 1 : 0;
        if (existing != bitValue) {
            error = "conflicting encodings for overlapping token fields";
            return false;
        }
    } else {
        slot.mask[byte] = static_cast<unsigned char>(slot.mask[byte] | mask);
        if (bitValue != 0) {
            slot.value[byte] =
                static_cast<unsigned char>(slot.value[byte] | mask);
        }
    }
    return true;
}

bool slotFullySpecified(const TokenSlot &slot) {
    for (std::size_t i = 0; i < slot.mask.size(); ++i) {
        if (slot.mask[i] != 0xff) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Syntactic index over the parsed specification
// ---------------------------------------------------------------------------

struct FieldRef {
    const TokenDef *token = nullptr;
    const FieldDef *field = nullptr;
};

struct Index {
    const Spec &spec;
    std::map<std::string, std::vector<FieldRef>> fields;
    std::map<std::string, std::vector<const FieldDef *>> contextFields;
    std::set<std::string> varnodes;
    std::set<std::string> tableNames;
    std::map<std::string, const AttachDef *> attachments;
    std::map<std::string, std::vector<const ConstructorDef *>> tables;
    std::vector<const ConstructorDef *> roots;
    std::map<const ConstructorDef *, std::size_t> sourceOrder;
    std::map<std::string, const WithBlock *> withBlocks;
    std::map<std::string, const BitRangeDef *> bitRanges;

    explicit Index(const Spec &value) : spec(value) { build(); }

    void build() {
        for (const TokenDef &token : spec.tokens) {
            for (const FieldDef &field : token.fields) {
                fields[field.name].push_back(FieldRef{&token, &field});
            }
        }
        for (const ContextDef &context : spec.contexts) {
            for (const FieldDef &field : context.fields) {
                contextFields[field.name].push_back(&field);
            }
        }
        for (const VarnodeDef &varnode : spec.varnodes) {
            for (const std::string &name : varnode.names) {
                varnodes.insert(name);
            }
        }
        for (const AttachDef &attachment : spec.attachments) {
            for (const std::string &name : attachment.names) {
                if (attachments.find(name) == attachments.end()) {
                    attachments[name] = &attachment;
                }
            }
        }
        for (const BitRangeDef &range : spec.bitRanges) {
            bitRanges[range.name] = &range;
        }
        for (const WithBlock &block : spec.withBlocks) {
            withBlocks[block.header] = &block;
        }
        for (std::size_t i = 0; i < spec.constructors.size(); ++i) {
            const ConstructorDef &constructor = spec.constructors[i];
            sourceOrder[&constructor] = i;
            if (!constructor.table.empty()) {
                tableNames.insert(constructor.table);
                tables[constructor.table].push_back(&constructor);
            } else {
                roots.push_back(&constructor);
            }
        }
        // Constructors nested in a with block are also stored flat and may
        // have a table name.  `roots` already contains the tableless ones.
        for (const auto &entry : tables) {
            tableNames.insert(entry.first);
        }
    }

    const FieldRef *findField(const std::string &name,
                              const TokenDef *preferred,
                              const std::vector<TokenSlot> &slots,
                              long long position) const {
        const auto found = fields.find(name);
        if (found == fields.end() || found->second.empty()) {
            return nullptr;
        }
        if (preferred != nullptr) {
            for (const FieldRef &ref : found->second) {
                if (ref.token == preferred) {
                    return &ref;
                }
            }
        }
        if (position >= 0 &&
            static_cast<std::size_t>(position) < slots.size()) {
            const TokenDef *current = slots[static_cast<std::size_t>(position)]
                                          .definition;
            if (current != nullptr) {
                for (const FieldRef &ref : found->second) {
                    if (ref.token == current) {
                        return &ref;
                    }
                }
            }
        }
        for (const FieldRef &ref : found->second) {
            for (const TokenSlot &slot : slots) {
                if (slot.definition == ref.token) {
                    return &ref;
                }
            }
        }
        return &found->second.front();
    }
};

// ---------------------------------------------------------------------------
// Display shapes
// ---------------------------------------------------------------------------

enum class PieceKind { Literal, OptionalHash, Placeholder, Skip };

struct Piece {
    PieceKind kind = PieceKind::Literal;
    std::string text;
    // True when this placeholder names a subtable.  Subtable operands may
    // start with punctuation such as `#`, `[` or `(`; a plain field operand
    // may not, because that punctuation must match a display literal.
    bool tablePlaceholder = false;
};

struct DisplayInfo {
    std::vector<Piece> pieces;
    std::string firstLiteral;
};

void collectPatternNames(const PatternPtr &pattern,
                         std::set<std::string> &names) {
    if (!pattern) {
        return;
    }
    if (pattern->kind == PatternKind::Operand ||
        pattern->kind == PatternKind::Constraint) {
        if (!pattern->name.empty()) {
            names.insert(pattern->name);
        }
    }
    for (const PatternPtr &part : pattern->parts) {
        collectPatternNames(part, names);
    }
}

void collectAssignedNames(const std::vector<StmtPtr> &statements,
                          std::set<std::string> &names) {
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == StmtKind::Assign && statement->target &&
            statement->target->kind == ExprKind::Identifier) {
            names.insert(statement->target->text);
        }
        if (statement->kind == StmtKind::LocalDecl && !statement->name.empty()) {
            names.insert(statement->name);
        }
        collectAssignedNames(statement->body, names);
    }
}

DisplayInfo describeDisplay(const ConstructorDef &constructor,
                            const Index &index) {
    DisplayInfo info;
    std::vector<LexToken> tokens;
    std::string error;
    lexText(constructor.display, false, tokens, error);

    std::set<std::string> patternNames;
    collectPatternNames(constructor.pattern, patternNames);
    std::set<std::string> assigned;
    collectAssignedNames(constructor.disassembly, assigned);

    for (const LexToken &token : tokens) {
        Piece piece;
        if (token.kind == LexToken::Kind::Punct) {
            if (token.text == "^") {
                piece.kind = PieceKind::Skip;
            } else if (token.text == "#") {
                piece.kind = PieceKind::OptionalHash;
            } else {
                piece.kind = PieceKind::Literal;
                piece.text = token.text;
            }
        } else if (token.kind == LexToken::Kind::String) {
            piece.kind = PieceKind::Literal;
            piece.text = token.text;
        } else {
            const bool isPattern = patternNames.count(token.text) != 0;
            const bool isAssigned = assigned.count(token.text) != 0;
            const bool isVarnode = index.varnodes.count(token.text) != 0;
            const bool isField = index.fields.count(token.text) != 0 ||
                                 index.contextFields.count(token.text) != 0;
            const bool isTable = index.tableNames.count(token.text) != 0;
            if (isPattern && isVarnode && !isField && !isTable) {
                piece.kind = PieceKind::Literal;
                piece.text = token.text;
            } else if (isPattern || isAssigned ||
                       (isTable && !isField)) {
                piece.kind = PieceKind::Placeholder;
                piece.text = token.text;
                piece.tablePlaceholder = isTable;
            } else {
                piece.kind = PieceKind::Literal;
                piece.text = token.text;
            }
        }
        if (info.firstLiteral.empty() &&
            piece.kind == PieceKind::Literal) {
            info.firstLiteral = piece.text;
        }
        info.pieces.push_back(std::move(piece));
    }
    return info;
}

// ---------------------------------------------------------------------------
// Display matching
// ---------------------------------------------------------------------------

using DisplayBindings = std::map<std::string, std::string>;

struct MatchResult {
    DisplayBindings bindings;
    int score = 0;
};

bool literalMatches(const Piece &piece, const LexToken &token) {
    if (piece.kind != PieceKind::Literal) {
        return false;
    }
    if (token.kind == LexToken::Kind::Punct ||
        token.kind == LexToken::Kind::String) {
        return token.text == piece.text;
    }
    return equalsIgnoreCase(token.text, piece.text);
}

std::size_t nextNonSkip(const std::vector<Piece> &pieces, std::size_t index) {
    while (index < pieces.size() && pieces[index].kind == PieceKind::Skip) {
        ++index;
    }
    return index;
}

bool sameBindings(const DisplayBindings &a, const DisplayBindings &b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (const auto &entry : a) {
        const auto found = b.find(entry.first);
        if (found == b.end() || found->second != entry.second) {
            return false;
        }
    }
    return true;
}

void matchDisplayFrom(const std::vector<Piece> &pieces, std::size_t pieceIndex,
                      const std::vector<LexToken> &input,
                      std::size_t inputIndex, DisplayBindings bindings,
                      int score, int &budget, std::vector<MatchResult> &out,
                      std::size_t limit) {
    if (--budget < 0 || out.size() >= limit) {
        return;
    }
    pieceIndex = nextNonSkip(pieces, pieceIndex);
    if (pieceIndex >= pieces.size()) {
        if (inputIndex == input.size()) {
            for (const MatchResult &existing : out) {
                if (sameBindings(existing.bindings, bindings)) {
                    return;
                }
            }
            out.push_back(MatchResult{bindings, score});
        }
        return;
    }
    const Piece &piece = pieces[pieceIndex];
    if (piece.kind == PieceKind::OptionalHash) {
        if (inputIndex < input.size() &&
            input[inputIndex].kind == LexToken::Kind::Punct &&
            input[inputIndex].text == "#") {
            matchDisplayFrom(pieces, pieceIndex + 1, input, inputIndex + 1,
                             bindings, score + 2, budget, out, limit);
        }
        matchDisplayFrom(pieces, pieceIndex + 1, input, inputIndex, bindings,
                         score - 1, budget, out, limit);
        return;
    }
    if (piece.kind == PieceKind::Literal) {
        if (inputIndex >= input.size()) {
            return;
        }
        if (literalMatches(piece, input[inputIndex])) {
            matchDisplayFrom(pieces, pieceIndex + 1, input, inputIndex + 1,
                             bindings, score + 2, budget, out, limit);
        }
        // Concatenation: `sk^CC` prints as `skeq`.  A literal that is a
        // proper prefix of the input token is split only when a `^` joins it
        // to a following placeholder.
        const std::size_t placeholderIndex = nextNonSkip(pieces, pieceIndex + 1);
        bool sawConcat = false;
        for (std::size_t i = pieceIndex + 1; i < placeholderIndex; ++i) {
            if (pieces[i].kind == PieceKind::Skip) {
                sawConcat = true;
            }
        }
        if (sawConcat && placeholderIndex < pieces.size() &&
            pieces[placeholderIndex].kind == PieceKind::Placeholder &&
            input[inputIndex].kind != LexToken::Kind::Punct &&
            input[inputIndex].text.size() > piece.text.size() &&
            startsWithIgnoreCase(input[inputIndex].text, piece.text)) {
            DisplayBindings next = bindings;
            next[pieces[placeholderIndex].text] =
                input[inputIndex].text.substr(piece.text.size());
            matchDisplayFrom(pieces, placeholderIndex + 1, input,
                             inputIndex + 1, next, score + 2, budget, out,
                             limit);
        }
        return;
    }
    if (piece.kind == PieceKind::Placeholder) {
        if (inputIndex >= input.size()) {
            return;
        }
        if (input[inputIndex].kind == LexToken::Kind::Punct) {
            // A subtable operand may be a bracketed or immediate-shaped
            // spelling.  A plain field placeholder may only bind an actual
            // value token: punctuation such as `#` must be matched by the
            // display itself, otherwise immediate and direct addressing modes
            // become indistinguishable.
            if (!piece.tablePlaceholder) {
                return;
            }
            const std::string &start = input[inputIndex].text;
            if (start != "#" && start != "[" && start != "(" &&
                start != "{") {
                return;
            }
        }
        const std::size_t remaining = input.size() - inputIndex;
        const std::size_t maximum = std::min<std::size_t>(remaining, 32);
        for (std::size_t count = 1; count <= maximum; ++count) {
            DisplayBindings next = bindings;
            next[piece.text] = joinTokens(input, inputIndex, inputIndex + count);
            matchDisplayFrom(pieces, pieceIndex + 1, input,
                             inputIndex + count, next, score + 1, budget, out,
                             limit);
            if (out.size() >= limit) {
                return;
            }
        }
    }
}

std::vector<MatchResult> matchDisplay(const DisplayInfo &display,
                                      const std::vector<LexToken> &input,
                                      std::size_t limit = 24) {
    std::vector<MatchResult> results;
    DisplayBindings bindings;
    int budget = 20000;
    matchDisplayFrom(display.pieces, 0, input, 0, bindings, 0, budget, results,
                     limit);
    std::stable_sort(results.begin(), results.end(),
                     [](const MatchResult &a, const MatchResult &b) {
                         return a.score > b.score;
                     });
    return results;
}

// ---------------------------------------------------------------------------
// Encoding context
// ---------------------------------------------------------------------------

struct EncodeContext {
    std::vector<TokenSlot> slots;
    std::map<std::string, long long> fieldValues;
    std::map<std::string, long long> operandValues;
    DisplayBindings displayBindings;
    std::map<std::string, long long> contextValues;
    bool allowUnspecified = false;
    // Sum of display-match scores for subtables selected while encoding this
    // context.  Used as a tie-breaker: an optional `#` that was actually
    // matched is a better fit than one that was skipped.
    int nestedScore = 0;
};

bool normalizeFieldValue(long long value, long long width, bool isSigned,
                         unsigned long long &bits, std::string &error) {
    if (width <= 0 || width > 64) {
        error = "unsupported field width";
        return false;
    }
    const unsigned long long mask =
        width >= 64 ? ~0ULL : ((1ULL << static_cast<unsigned>(width)) - 1ULL);
    if (value < 0) {
        if (!isSigned) {
            error = "negative value " + std::to_string(value) +
                    " is not allowed for an unsigned field";
            return false;
        }
        if (width < 64) {
            const long long minimum = -(1LL << (static_cast<unsigned>(width) - 1));
            if (value < minimum) {
                error = "value " + std::to_string(value) +
                        " does not fit in a signed " + std::to_string(width) +
                        "-bit field";
                return false;
            }
        }
        bits = static_cast<unsigned long long>(value) & mask;
        return true;
    }
    const unsigned long long magnitude = static_cast<unsigned long long>(value);
    if (width < 64 && magnitude > mask) {
        error = "value " + std::to_string(value) + " does not fit in a " +
                std::to_string(width) + "-bit field";
        return false;
    }
    bits = magnitude & mask;
    return true;
}

long long selectSlot(EncodeContext &context, const TokenDef *definition,
                     long long position, std::string &error) {
    if (definition == nullptr) {
        error = "pattern field has no token definition";
        return -1;
    }
    if (position < 0) {
        position = 0;
    }
    const std::size_t wanted = static_cast<std::size_t>(position);
    while (context.slots.size() <= wanted) {
        context.slots.push_back(TokenSlot());
    }
    if (context.slots[wanted].definition == nullptr) {
        initializeSlot(context.slots[wanted], *definition);
        return position;
    }
    if (context.slots[wanted].definition == definition) {
        return position;
    }
    for (std::size_t i = wanted; i < context.slots.size(); ++i) {
        if (context.slots[i].definition == definition) {
            return static_cast<long long>(i);
        }
        if (context.slots[i].definition == nullptr) {
            initializeSlot(context.slots[i], *definition);
            return static_cast<long long>(i);
        }
    }
    context.slots.push_back(TokenSlot());
    initializeSlot(context.slots.back(), *definition);
    return static_cast<long long>(context.slots.size() - 1);
}

bool setFieldBits(EncodeContext &context, const Index &index,
                  const std::string &name, long long value, long long position,
                  std::string &error) {
    const FieldRef *reference =
        index.findField(name, nullptr, context.slots, position);
    if (reference == nullptr || reference->field == nullptr ||
        reference->token == nullptr) {
        error = "unresolved pattern field '" + name + "'";
        return false;
    }
    const FieldDef &field = *reference->field;
    const long long width = field.high - field.low + 1;
    unsigned long long bits = 0;
    if (!normalizeFieldValue(value, width, isSignedField(field), bits, error)) {
        error = "field '" + name + "': " + error;
        return false;
    }
    const long long slotIndex =
        selectSlot(context, reference->token, position, error);
    if (slotIndex < 0) {
        return false;
    }
    TokenSlot &slot = context.slots[static_cast<std::size_t>(slotIndex)];
    for (long long bit = 0; bit < width; ++bit) {
        const int bitValue = static_cast<int>((bits >> bit) & 1ULL);
        if (!setSlotBit(slot, field.low + bit, bitValue, error)) {
            error = "field '" + name + "': " + error;
            return false;
        }
    }
    context.fieldValues[name] = value;
    return true;
}

bool setContextField(EncodeContext &context, const Index &index,
                     const std::string &name, long long value,
                     std::string &error) {
    const auto found = index.contextFields.find(name);
    if (found == index.contextFields.end() || found->second.empty()) {
        return false;
    }
    const FieldDef &field = *found->second.front();
    const long long width = field.high - field.low + 1;
    unsigned long long bits = 0;
    if (!normalizeFieldValue(value, width, isSignedField(field), bits, error)) {
        error = "context field '" + name + "': " + error;
        return false;
    }
    const auto existing = context.contextValues.find(name);
    if (existing != context.contextValues.end() && existing->second != value) {
        error = "conflicting values for context field '" + name + "'";
        return false;
    }
    context.contextValues[name] = value;
    return true;
}

bool resolveAttachmentValue(const Index &index, const std::string &fieldName,
                            const std::string &text, long long &out,
                            std::string &error) {
    const auto found = index.attachments.find(fieldName);
    if (found == index.attachments.end() || found->second == nullptr) {
        long long number = 0;
        std::string parseError;
        if (parseIntegerLiteral(text, number, parseError)) {
            out = number;
            return true;
        }
        if (index.varnodes.count(text) != 0) {
            error = "register '" + text +
                    "' cannot be encoded in field '" + fieldName +
                    "': the field has no attachment list";
            return false;
        }
        error = "unresolved symbol '" + text + "' for operand '" + fieldName +
                "'";
        return false;
    }
    const AttachDef &attachment = *found->second;
    const std::string kind = lowerCopy(attachment.kind);
    if (kind == "values") {
        // String-valued entries are matched literally; numeric entries are
        // matched by value so `9` selects the entry written `9`.
        for (std::size_t i = 0; i < attachment.values.size(); ++i) {
            if (attachment.values[i] == text) {
                out = static_cast<long long>(i);
                return true;
            }
        }
        long long number = 0;
        std::string parseError;
        if (!parseIntegerLiteral(text, number, parseError)) {
            error = "attachment for field '" + fieldName +
                    "' expects a number, not '" + text + "'";
            return false;
        }
        for (std::size_t i = 0; i < attachment.values.size(); ++i) {
            long long candidate = 0;
            std::string ignored;
            if (parseIntegerLiteral(attachment.values[i], candidate, ignored) &&
                candidate == number) {
                out = static_cast<long long>(i);
                return true;
            }
        }
        error = "value " + std::to_string(number) +
                " is not in the attachment list for field '" + fieldName + "'";
        return false;
    }
    // attach variables / attach names
    for (std::size_t i = 0; i < attachment.values.size(); ++i) {
        if (attachment.values[i] == "_") {
            continue;
        }
        if (attachment.values[i] == text) {
            out = static_cast<long long>(i);
            return true;
        }
    }
    error = "unknown " + std::string(kind == "names" ? "name" : "register") +
            " '" + text + "' for field '" + fieldName + "'";
    return false;
}

// ---------------------------------------------------------------------------
// Expressions
// ---------------------------------------------------------------------------

bool lookupValue(const EncodeContext &context, const std::string &name,
                 long long &out) {
    auto operand = context.operandValues.find(name);
    if (operand != context.operandValues.end()) {
        out = operand->second;
        return true;
    }
    auto field = context.fieldValues.find(name);
    if (field != context.fieldValues.end()) {
        out = field->second;
        return true;
    }
    auto ctxValue = context.contextValues.find(name);
    if (ctxValue != context.contextValues.end()) {
        out = ctxValue->second;
        return true;
    }
    return false;
}

bool evaluateExpr(const ExprPtr &expr, const EncodeContext &context,
                  long long &out, std::string &error) {
    if (!expr) {
        error = "empty expression";
        return false;
    }
    switch (expr->kind) {
    case ExprKind::IntLiteral:
        out = expr->intValue;
        return true;
    case ExprKind::Identifier:
        if (lookupValue(context, expr->text, out)) {
            return true;
        }
        error = "unresolved identifier '" + expr->text + "' in expression";
        return false;
    case ExprKind::Unary: {
        long long value = 0;
        if (!evaluateExpr(expr->args.empty() ? nullptr : expr->args[0],
                          context, value, error)) {
            return false;
        }
        if (expr->text == "-") {
            out = -value;
        } else if (expr->text == "~") {
            out = ~value;
        } else if (expr->text == "!") {
            out = value == 0 ? 1 : 0;
        } else {
            error = "unsupported unary operator '" + expr->text + "'";
            return false;
        }
        return true;
    }
    case ExprKind::Binary: {
        if (expr->args.size() < 2) {
            error = "malformed binary expression";
            return false;
        }
        long long left = 0;
        long long right = 0;
        if (!evaluateExpr(expr->args[0], context, left, error) ||
            !evaluateExpr(expr->args[1], context, right, error)) {
            return false;
        }
        const std::string &op = expr->text;
        if (op == "+") {
            out = left + right;
        } else if (op == "-") {
            out = left - right;
        } else if (op == "*") {
            out = left * right;
        } else if (op == "/" || op == "s/") {
            if (right == 0) {
                error = "division by zero in expression";
                return false;
            }
            out = left / right;
        } else if (op == "%" || op == "s%") {
            if (right == 0) {
                error = "division by zero in expression";
                return false;
            }
            out = left % right;
        } else if (op == "<<" || op == ">>" || op == "s>>") {
            if (right < 0 || right >= 64) {
                error = "shift amount out of range in expression";
                return false;
            }
            if (op == "<<") {
                out = static_cast<long long>(
                    static_cast<unsigned long long>(left)
                    << static_cast<unsigned>(right));
            } else if (op == ">>") {
                out = static_cast<long long>(
                    static_cast<unsigned long long>(left)
                    >> static_cast<unsigned>(right));
            } else {
                out = left >> right;
            }
        } else if (op == "&" || op == "$and") {
            out = left & right;
        } else if (op == "|" || op == "$or") {
            out = left | right;
        } else if (op == "^" || op == "$xor") {
            out = left ^ right;
        } else if (op == "==" || op == "f==") {
            out = left == right ? 1 : 0;
        } else if (op == "!=" || op == "f!=") {
            out = left != right ? 1 : 0;
        } else if (op == "<" || op == "s<" || op == "f<") {
            out = left < right ? 1 : 0;
        } else if (op == ">" || op == "s>" || op == "f>") {
            out = left > right ? 1 : 0;
        } else if (op == "<=" || op == "s<=" || op == "f<=") {
            out = left <= right ? 1 : 0;
        } else if (op == ">=" || op == "s>=" || op == "f>=") {
            out = left >= right ? 1 : 0;
        } else if (op == "&&") {
            out = (left != 0 && right != 0) ? 1 : 0;
        } else if (op == "||") {
            out = (left != 0 || right != 0) ? 1 : 0;
        } else {
            error = "unsupported operator '" + op + "' in expression";
            return false;
        }
        return true;
    }
    default:
        error = "unsupported expression kind in a constructor constraint";
        return false;
    }
}

bool exprMentions(const ExprPtr &expr, const std::string &name) {
    if (!expr) {
        return false;
    }
    if (expr->kind == ExprKind::Identifier && expr->text == name) {
        return true;
    }
    for (const ExprPtr &argument : expr->args) {
        if (exprMentions(argument, name)) {
            return true;
        }
    }
    return false;
}

// Inverts the small integer expressions used by display-only locals such as
// `[ computed = (simm1213 << 8) | imm0007 ]`.  The result maps pattern field
// names to the values they must take for the supplied display value.
bool invertDisplayExpr(const ExprPtr &expr, long long value,
                       std::map<std::string, long long> &fields,
                       std::string &error) {
    if (!expr) {
        error = "empty display expression";
        return false;
    }
    if (expr->kind == ExprKind::Identifier) {
        fields[expr->text] = value;
        return true;
    }
    if (expr->kind == ExprKind::IntLiteral) {
        if (expr->intValue != value) {
            error = "display expression constant does not match the operand";
            return false;
        }
        return true;
    }
    if (expr->kind == ExprKind::Unary && expr->text == "-" &&
        !expr->args.empty()) {
        return invertDisplayExpr(expr->args[0], -value, fields, error);
    }
    if (expr->kind != ExprKind::Binary || expr->args.size() < 2) {
        error = "cannot invert the display expression for this operand";
        return false;
    }
    const ExprPtr &left = expr->args[0];
    const ExprPtr &right = expr->args[1];
    const std::string &op = expr->text;
    // (a << N) | b  and  (a << N) + b
    if ((op == "|" || op == "+" || op == "$or") && left &&
        left->kind == ExprKind::Binary && left->text == "<<" &&
        left->args.size() >= 2 && left->args[0] &&
        left->args[0]->kind == ExprKind::Identifier && left->args[1] &&
        left->args[1]->kind == ExprKind::IntLiteral && right &&
        right->kind == ExprKind::Identifier) {
        const long long shift = left->args[1]->intValue;
        if (shift < 0 || shift >= 64) {
            error = "display shift amount out of range";
            return false;
        }
        fields[left->args[0]->text] = value >> shift;
        const unsigned long long mask =
            shift == 0 ? 0ULL : ((1ULL << static_cast<unsigned>(shift)) - 1ULL);
        fields[right->text] = value & static_cast<long long>(mask);
        return true;
    }
    if (left && left->kind == ExprKind::Identifier && right &&
        right->kind == ExprKind::IntLiteral) {
        if (op == "+") {
            fields[left->text] = value - right->intValue;
            return true;
        }
        if (op == "-") {
            fields[left->text] = value + right->intValue;
            return true;
        }
        if (op == "*") {
            if (right->intValue != 0 && value % right->intValue == 0) {
                fields[left->text] = value / right->intValue;
                return true;
            }
            error = "cannot invert multiplication in a display expression";
            return false;
        }
        if (op == "/") {
            fields[left->text] = value * right->intValue;
            return true;
        }
    }
    // b | (a << N)
    if ((op == "|" || op == "+" || op == "$or") && right &&
        right->kind == ExprKind::Binary && right->text == "<<" &&
        right->args.size() >= 2 && right->args[0] &&
        right->args[0]->kind == ExprKind::Identifier && right->args[1] &&
        right->args[1]->kind == ExprKind::IntLiteral && left &&
        left->kind == ExprKind::Identifier) {
        const long long shift = right->args[1]->intValue;
        if (shift < 0 || shift >= 64) {
            error = "display shift amount out of range";
            return false;
        }
        fields[right->args[0]->text] = value >> shift;
        const unsigned long long mask =
            shift == 0 ? 0ULL : ((1ULL << static_cast<unsigned>(shift)) - 1ULL);
        fields[left->text] = value & static_cast<long long>(mask);
        return true;
    }
    error = "cannot invert the display expression for this operand";
    return false;
}

// ---------------------------------------------------------------------------
// Encoder forward declarations
// ---------------------------------------------------------------------------

bool encodePattern(const PatternPtr &pattern, EncodeContext &context,
                   const Index &index, long long position,
                   long long &nextPosition, int depth, std::string &error);

bool encodeConstructor(const ConstructorDef &constructor,
                       const DisplayBindings &displayBindings,
                       EncodeContext &context, const Index &index,
                       long long startPosition, long long &consumed,
                       int depth, std::string &error);

// ---------------------------------------------------------------------------
// Encoder helpers
// ---------------------------------------------------------------------------

void collectAssignments(const std::vector<StmtPtr> &statements,
                        std::vector<const Stmt *> &out) {
    for (const StmtPtr &statement : statements) {
        if (!statement) {
            continue;
        }
        if (statement->kind == StmtKind::Assign) {
            out.push_back(statement.get());
        }
        collectAssignments(statement->body, out);
    }
}

// Some constructors bind a field through an implicit varnode, for example
// `rd: zero is r0711 & zero & op0711=0`.  If the display does not name the
// field, but the pattern contains a varnode that appears in the field's
// attachment list, use that varnode's index.
void prepareImplicitAttachments(EncodeContext &context,
                                const ConstructorDef &constructor,
                                const Index &index) {
    std::set<std::string> patternNames;
    collectPatternNames(constructor.pattern, patternNames);
    for (const auto &entry : index.attachments) {
        const std::string &fieldName = entry.first;
        const AttachDef *attachment = entry.second;
        if (attachment == nullptr ||
            context.operandValues.count(fieldName) != 0 ||
            context.displayBindings.count(fieldName) != 0) {
            continue;
        }
        for (const std::string &name : patternNames) {
            if (index.varnodes.count(name) == 0) {
                continue;
            }
            long long found = -1;
            for (std::size_t i = 0; i < attachment->values.size(); ++i) {
                if (attachment->values[i] != "_" &&
                    attachment->values[i] == name) {
                    found = static_cast<long long>(i);
                    break;
                }
            }
            if (found >= 0) {
                context.operandValues[fieldName] = found;
                break;
            }
        }
    }
}

// Applies constructor-local context assignments (`[ computed = ... ]`) to a
// display-only operand.  Only arithmetic that can be inverted is accepted;
// address-relative expressions fail explicitly.
bool applyDisplayInversion(EncodeContext &context,
                           const ConstructorDef &constructor,
                           std::string &error) {
    std::vector<const Stmt *> assignments;
    collectAssignments(constructor.disassembly, assignments);
    for (const Stmt *statement : assignments) {
        if (statement->target == nullptr ||
            statement->target->kind != ExprKind::Identifier) {
            continue;
        }
        const std::string &target = statement->target->text;
        const auto binding = context.displayBindings.find(target);
        if (binding == context.displayBindings.end()) {
            continue;
        }
        long long value = 0;
        std::string parseError;
        if (!parseIntegerLiteral(binding->second, value, parseError)) {
            // A non-numeric display local is not something this assembler
            // needs to invert; it will be rejected later if it is used as an
            // operand value.
            continue;
        }
        if (exprMentions(statement->value, "inst_start") ||
            exprMentions(statement->value, "inst_next")) {
            error = "operand '" + target +
                    "' depends on an instruction address; branch-target and "
                    "PC-relative assembly are not supported";
            return false;
        }
        std::map<std::string, long long> solved;
        if (!invertDisplayExpr(statement->value, value, solved, error)) {
            error = "operand '" + target + "': " + error;
            return false;
        }
        for (const auto &entry : solved) {
            const auto existing = context.operandValues.find(entry.first);
            if (existing != context.operandValues.end() &&
                existing->second != entry.second) {
                error = "operand '" + target +
                        "' yields conflicting values for field '" +
                        entry.first + "'";
                return false;
            }
            context.operandValues[entry.first] = entry.second;
        }
        context.operandValues[target] = value;
    }
    return true;
}

bool encodeFieldOperand(const std::string &name, EncodeContext &context,
                        const Index &index, long long position,
                        long long &nextPosition, std::string &error) {
    long long value = 0;
    bool haveValue = false;
    const auto numeric = context.operandValues.find(name);
    if (numeric != context.operandValues.end()) {
        value = numeric->second;
        haveValue = true;
    } else if (index.fields.count(name) == 0 &&
               index.contextFields.count(name) != 0) {
        const auto binding = context.displayBindings.find(name);
        if (binding == context.displayBindings.end()) {
            error = "operand '" + name +
                    "' is a context field but the display does not provide it";
            return false;
        }
        std::string parseError;
        if (!parseIntegerLiteral(binding->second, value, parseError)) {
            error = "context field '" + name +
                    "' requires a numeric operand, not '" + binding->second +
                    "'";
            return false;
        }
        haveValue = true;
    } else {
        const auto binding = context.displayBindings.find(name);
        if (binding != context.displayBindings.end()) {
            if (!resolveAttachmentValue(index, name, binding->second, value,
                                        error)) {
                return false;
            }
            haveValue = true;
        } else {
            const auto existing = context.fieldValues.find(name);
            if (existing != context.fieldValues.end()) {
                value = existing->second;
                haveValue = true;
            }
        }
    }
    if (!haveValue) {
        if (index.varnodes.count(name) != 0) {
            nextPosition = position;
            return true;
        }
        error = "operand '" + name +
                "' has no value in the constructor display";
        return false;
    }
    if (index.fields.count(name) != 0) {
        if (!setFieldBits(context, index, name, value, position, error)) {
            return false;
        }
    } else if (index.contextFields.count(name) != 0) {
        if (!setContextField(context, index, name, value, error)) {
            return false;
        }
    } else if (index.bitRanges.count(name) != 0) {
        error = "bitrange operand '" + name +
                "' is not supported by the assembler";
        return false;
    } else if (index.varnodes.count(name) != 0) {
        // Implicit varnode: no bits.
    } else {
        error = "unresolved operand '" + name + "'";
        return false;
    }
    nextPosition = position;
    return true;
}

bool encodeConstraint(const PatternPtr &pattern, EncodeContext &context,
                      const Index &index, long long position,
                      long long &nextPosition, std::string &error) {
    const std::string &name = pattern->name;
    long long value = 0;
    if (!evaluateExpr(pattern->value, context, value, error)) {
        return false;
    }
    const bool isField = index.fields.count(name) != 0;
    const bool isContext = index.contextFields.count(name) != 0;
    if (index.bitRanges.count(name) != 0) {
        error = "bitrange constraint '" + name +
                "' is not supported by the assembler";
        return false;
    }
    if (pattern->op == "=") {
        if (isField) {
            if (!setFieldBits(context, index, name, value, position, error)) {
                return false;
            }
        } else if (isContext) {
            if (!setContextField(context, index, name, value, error)) {
                return false;
            }
        } else {
            error = "constraint references unknown field '" + name + "'";
            return false;
        }
        nextPosition = position;
        return true;
    }
    long long current = 0;
    if (!lookupValue(context, name, current)) {
        error = "constraint '" + name + " " + pattern->op +
                "' cannot be encoded because the field has no value";
        return false;
    }
    bool holds = false;
    if (pattern->op == "!=") {
        holds = current != value;
    } else if (pattern->op == "<") {
        holds = current < value;
    } else if (pattern->op == "<=") {
        holds = current <= value;
    } else if (pattern->op == ">") {
        holds = current > value;
    } else if (pattern->op == ">=") {
        holds = current >= value;
    } else {
        error = "unsupported constraint operator '" + pattern->op + "'";
        return false;
    }
    if (!holds) {
        error = "operand value " + std::to_string(current) +
                " does not satisfy constraint '" + name + " " + pattern->op +
                " " + std::to_string(value) + "'";
        return false;
    }
    nextPosition = position;
    return true;
}

// ---------------------------------------------------------------------------
// Pattern encoder
// ---------------------------------------------------------------------------

std::string candidateName(const ConstructorDef &constructor) {
    std::string name;
    if (!constructor.table.empty()) {
        name += constructor.table;
        name += "/";
    }
    name += constructor.display.empty() ? std::string("<no display>")
                                        : constructor.display;
    if (!constructor.location.file.empty() || constructor.location.line > 0) {
        name += " (";
        if (!constructor.location.file.empty()) {
            name += constructor.location.file;
            name += ":";
        }
        name += std::to_string(constructor.location.line);
        name += ")";
    }
    return name;
}

bool checkContiguous(const EncodeContext &context, std::string &error) {
    for (std::size_t i = 0; i < context.slots.size(); ++i) {
        const TokenSlot &slot = context.slots[i];
        if (slot.definition == nullptr) {
            error = "token position " + std::to_string(i) +
                    " has no token definition";
            return false;
        }
        if (slot.definition->size <= 0 || slot.definition->size % 8 != 0) {
            error = "token '" + slot.definition->name + "' has " +
                    std::to_string(slot.definition->size) +
                    " bits; assembler tokens must be a positive multiple of 8";
            return false;
        }
    }
    return true;
}

bool checkCoverage(const EncodeContext &context, std::string &error) {
    if (context.allowUnspecified) {
        return true;
    }
    for (std::size_t i = 0; i < context.slots.size(); ++i) {
        if (!slotFullySpecified(context.slots[i])) {
            long long missing = -1;
            for (std::size_t byte = 0;
                 byte < context.slots[i].mask.size() && missing < 0; ++byte) {
                for (unsigned bit = 0; bit < 8; ++bit) {
                    if ((context.slots[i].mask[byte] &
                         static_cast<unsigned char>(1u << bit)) == 0) {
                        missing = static_cast<long long>(byte * 8 + bit);
                        break;
                    }
                }
            }
            error = "constructor leaves unspecified bits in token position " +
                    std::to_string(i) + " (token '" +
                    context.slots[i].definition->name + "', first missing bit " +
                    std::to_string(missing) + ")";
            return false;
        }
    }
    return true;
}

std::size_t encodedByteSize(const EncodeContext &context) {
    std::size_t total = 0;
    for (const TokenSlot &slot : context.slots) {
        total += slot.value.size();
    }
    return total;
}

bool sameTokenEncoding(const EncodeContext &a, const EncodeContext &b) {
    if (a.slots.size() != b.slots.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.slots.size(); ++i) {
        if (a.slots[i].definition != b.slots[i].definition ||
            a.slots[i].value != b.slots[i].value ||
            a.slots[i].mask != b.slots[i].mask) {
            return false;
        }
    }
    return true;
}

bool mergeSlots(EncodeContext &parent, long long start,
                const EncodeContext &child, std::string &error) {
    if (start < 0) {
        error = "invalid subtable position";
        return false;
    }
    const std::size_t base = static_cast<std::size_t>(start);
    while (parent.slots.size() < base + child.slots.size()) {
        parent.slots.push_back(TokenSlot());
    }
    for (std::size_t i = 0; i < child.slots.size(); ++i) {
        TokenSlot &destination = parent.slots[base + i];
        const TokenSlot &source = child.slots[i];
        if (destination.definition == nullptr) {
            destination = source;
            continue;
        }
        if (destination.definition != source.definition) {
            error = "subtable token '" +
                    std::string(source.definition ? source.definition->name
                                                  : "<unknown>") +
                    "' conflicts with enclosing token '" +
                    destination.definition->name + "' at position " +
                    std::to_string(base + i);
            return false;
        }
        if (destination.value.size() != source.value.size()) {
            error = "subtable token width mismatch at position " +
                    std::to_string(base + i);
            return false;
        }
        for (std::size_t byte = 0; byte < source.value.size(); ++byte) {
            const unsigned char common = static_cast<unsigned char>(
                destination.mask[byte] & source.mask[byte]);
            if ((static_cast<unsigned char>(destination.value[byte] ^
                                            source.value[byte]) &
                 common) != 0) {
                error = "subtable encoding conflicts with enclosing fields at "
                        "token position " +
                        std::to_string(base + i);
                return false;
            }
            destination.value[byte] = static_cast<unsigned char>(
                destination.value[byte] | source.value[byte]);
            destination.mask[byte] = static_cast<unsigned char>(
                destination.mask[byte] | source.mask[byte]);
        }
    }
    for (const auto &entry : child.fieldValues) {
        parent.fieldValues[entry.first] = entry.second;
    }
    return true;
}

// `text` is taken by value on purpose.  The caller may pass a string owned by
// `context.displayBindings`, and this function later reassigns `context` when
// it selects a compatible candidate.  A reference into that map would dangle
// across the reassignment (used by diagnostics and the ambiguity check).
bool encodeSubtable(const std::string &tableName, std::string text,
                    EncodeContext &context, const Index &index,
                    long long position, long long &nextPosition, int depth,
                    std::string &error) {
    if (depth > 16) {
        error = "subtable recursion limit exceeded at table '" + tableName + "'";
        return false;
    }
    const auto found = index.tables.find(tableName);
    if (found == index.tables.end() || found->second.empty()) {
        error = "no constructors are defined for table '" + tableName + "'";
        return false;
    }
    std::vector<LexToken> tokens;
    std::string lexError;
    if (!lexText(text, false, tokens, lexError)) {
        error = "cannot parse operand '" + text + "': " + lexError;
        return false;
    }
    if (tokens.empty()) {
        error = "empty operand for table '" + tableName + "'";
        return false;
    }

    struct Candidate {
        const ConstructorDef *constructor = nullptr;
        EncodeContext context;
        int score = 0;
        int nestedScore = 0;
        std::size_t size = 0;
        std::size_t order = 0;
        long long consumed = 0;
    };
    std::vector<Candidate> candidates;
    std::vector<std::string> displays;
    std::string firstError;
    for (const ConstructorDef *constructor : found->second) {
        if (constructor == nullptr || constructor->unimpl) {
            continue;
        }
        const DisplayInfo display = describeDisplay(*constructor, index);
        displays.push_back(candidateName(*constructor));
        const std::vector<MatchResult> matches =
            matchDisplay(display, tokens, 8);
        for (const MatchResult &match : matches) {
            EncodeContext child;
            child.operandValues = context.operandValues;
            child.displayBindings = match.bindings;
            long long consumed = 0;
            std::string childError;
            if (!encodeConstructor(*constructor, match.bindings, child, index,
                                   0, consumed, depth + 1, childError)) {
                if (firstError.empty()) {
                    firstError = childError;
                }
                continue;
            }
            Candidate candidate;
            candidate.constructor = constructor;
            candidate.context = std::move(child);
            candidate.score = match.score;
            candidate.nestedScore = candidate.context.nestedScore;
            candidate.size = encodedByteSize(candidate.context);
            const auto order = index.sourceOrder.find(constructor);
            candidate.order = order == index.sourceOrder.end()
                                  ? static_cast<std::size_t>(-1)
                                  : order->second;
            candidate.consumed = consumed;
            candidates.push_back(std::move(candidate));
        }
    }
    if (candidates.empty()) {
        error = "no constructor in table '" + tableName + "' matches '" +
                text + "'";
        if (!firstError.empty()) {
            error += " (" + firstError + ")";
        } else if (!displays.empty()) {
            error += "; candidates: " + joinStrings(displays, ", ");
        }
        return false;
    }
    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate &a, const Candidate &b) {
                         if (a.score != b.score) {
                             return a.score > b.score;
                         }
                         if (a.nestedScore != b.nestedScore) {
                             return a.nestedScore > b.nestedScore;
                         }
                         if (a.size != b.size) {
                             return a.size < b.size;
                         }
                         return a.order < b.order;
                     });
    // Try candidates in rank order and keep the first whose bits are
    // compatible with fields the enclosing constructor already encoded.
    std::vector<const Candidate *> compatible;
    std::string mergeError;
    const EncodeContext parent = context;
    for (const Candidate &candidate : candidates) {
        EncodeContext trial = parent;
        if (mergeSlots(trial, position, candidate.context, mergeError)) {
            if (compatible.empty()) {
                context = std::move(trial);
            }
            compatible.push_back(&candidate);
        }
    }
    if (compatible.empty()) {
        error = "table '" + tableName + "': " +
                (mergeError.empty() ? "no compatible constructor" : mergeError);
        return false;
    }
    const Candidate &best = *compatible.front();
    for (std::size_t i = 1; i < compatible.size(); ++i) {
        const Candidate &other = *compatible[i];
        if (other.score != best.score || other.nestedScore != best.nestedScore ||
            other.size != best.size) {
            break;
        }
        if (!sameTokenEncoding(best.context, other.context)) {
            error = "ambiguous operand '" + text + "': " +
                    candidateName(*best.constructor) + " or " +
                    candidateName(*other.constructor);
            return false;
        }
    }
    context.allowUnspecified =
        context.allowUnspecified || best.context.allowUnspecified;
    context.nestedScore += best.score + best.nestedScore;
    nextPosition = position + best.consumed;
    return true;
}

bool encodeOperand(const PatternPtr &pattern, EncodeContext &context,
                   const Index &index, long long position,
                   long long &nextPosition, int depth, std::string &error) {
    const std::string &name = pattern->name;
    if (index.fields.count(name) != 0) {
        return encodeFieldOperand(name, context, index, position,
                                  nextPosition, error);
    }
    if (index.bitRanges.count(name) != 0) {
        error = "bitrange operand '" + name +
                "' is not supported by the assembler";
        return false;
    }
    if (index.tables.count(name) != 0) {
        const auto binding = context.displayBindings.find(name);
        if (binding == context.displayBindings.end() ||
            binding->second.empty()) {
            error = "subtable operand '" + name +
                    "' is implicit in this constructor; the assembler can "
                    "only encode subtable operands that appear in the display";
            return false;
        }
        return encodeSubtable(name, binding->second, context, index, position,
                              nextPosition, depth, error);
    }
    if (index.contextFields.count(name) != 0) {
        const auto binding = context.displayBindings.find(name);
        long long value = 0;
        if (binding == context.displayBindings.end()) {
            const auto numeric = context.operandValues.find(name);
            if (numeric == context.operandValues.end()) {
                error = "context operand '" + name +
                        "' has no value in the constructor display";
                return false;
            }
            value = numeric->second;
        } else if (!parseIntegerLiteral(binding->second, value, error)) {
            error = "context operand '" + name + "': " + error;
            return false;
        }
        if (!setContextField(context, index, name, value, error)) {
            return false;
        }
        nextPosition = position;
        return true;
    }
    if (index.varnodes.count(name) != 0) {
        nextPosition = position;
        return true;
    }
    error = "unresolved pattern operand '" + name + "'";
    return false;
}

bool encodeAnd(const std::vector<PatternPtr> &parts, EncodeContext &context,
               const Index &index, long long position, long long &nextPosition,
               int depth, std::string &error);

bool encodeOr(const std::vector<PatternPtr> &parts, EncodeContext &context,
              const Index &index, long long position, long long &nextPosition,
              int depth, std::string &error);

bool encodePattern(const PatternPtr &pattern, EncodeContext &context,
                   const Index &index, long long position,
                   long long &nextPosition, int depth, std::string &error) {
    if (!pattern) {
        nextPosition = position;
        return true;
    }
    if (depth > 64) {
        error = "pattern recursion limit exceeded";
        return false;
    }
    switch (pattern->kind) {
    case PatternKind::Empty:
        nextPosition = position;
        return true;
    case PatternKind::Ellipsis:
        context.allowUnspecified = true;
        if (pattern->parts.empty()) {
            nextPosition = position;
            return true;
        }
        return encodePattern(pattern->parts.front(), context, index, position,
                             nextPosition, depth + 1, error);
    case PatternKind::Constraint:
        return encodeConstraint(pattern, context, index, position,
                                nextPosition, error);
    case PatternKind::Operand:
        return encodeOperand(pattern, context, index, position, nextPosition,
                             depth + 1, error);
    case PatternKind::And:
        return encodeAnd(pattern->parts, context, index, position,
                         nextPosition, depth + 1, error);
    case PatternKind::Or:
        return encodeOr(pattern->parts, context, index, position, nextPosition,
                        depth + 1, error);
    case PatternKind::Sequence:
        break;
    }
    // Sequence: each element starts a new token boundary.
    long long current = position;
    for (const PatternPtr &part : pattern->parts) {
        long long partEnd = current;
        if (!encodePattern(part, context, index, current, partEnd, depth + 1,
                           error)) {
            return false;
        }
        current = std::max(current + 1, partEnd);
    }
    nextPosition = current;
    return true;
}

bool patternContainsOr(const PatternPtr &pattern) {
    if (!pattern) {
        return false;
    }
    if (pattern->kind == PatternKind::Or) {
        return true;
    }
    for (const PatternPtr &part : pattern->parts) {
        if (patternContainsOr(part)) {
            return true;
        }
    }
    return false;
}

bool encodeAnd(const std::vector<PatternPtr> &parts, EncodeContext &context,
               const Index &index, long long position, long long &nextPosition,
               int depth, std::string &error) {
    // `&` binds fields of the same token.  A subtable operand may still
    // consume several slots (for example a 6502 addressing-mode operand that
    // covers opcode and data bytes), so track the furthest slot separately
    // without moving the base position for the remaining `&` elements.
    long long maxEnd = position;
    // Plain operands first, then elements that contain an Or alternative, and
    // finally constraints.  This lets an Or see fields bound by a sibling
    // operand even when the Or sits inside a nested `(...)` group.
    for (const PatternPtr &part : parts) {
        if (!part || part->kind == PatternKind::Constraint ||
            part->kind == PatternKind::Or || patternContainsOr(part)) {
            continue;
        }
        long long partEnd = position;
        if (!encodePattern(part, context, index, position, partEnd, depth + 1,
                           error)) {
            return false;
        }
        maxEnd = std::max(maxEnd, partEnd);
    }
    for (const PatternPtr &part : parts) {
        if (!part || part->kind == PatternKind::Constraint ||
            !patternContainsOr(part)) {
            continue;
        }
        long long partEnd = position;
        if (!encodePattern(part, context, index, position, partEnd, depth + 1,
                           error)) {
            return false;
        }
        maxEnd = std::max(maxEnd, partEnd);
    }
    for (const PatternPtr &part : parts) {
        if (!part || part->kind != PatternKind::Constraint) {
            continue;
        }
        long long partEnd = position;
        if (!encodePattern(part, context, index, position, partEnd, depth + 1,
                           error)) {
            return false;
        }
        maxEnd = std::max(maxEnd, partEnd);
    }
    nextPosition = maxEnd;
    return true;
}

bool encodeOr(const std::vector<PatternPtr> &parts, EncodeContext &context,
              const Index &index, long long position, long long &nextPosition,
              int depth, std::string &error) {
    struct Branch {
        EncodeContext context;
        long long next = 0;
    };
    std::vector<Branch> successes;
    std::string firstError;
    for (const PatternPtr &part : parts) {
        EncodeContext trial = context;
        long long trialEnd = position;
        std::string trialError;
        if (encodePattern(part, trial, index, position, trialEnd, depth + 1,
                          trialError)) {
            successes.push_back(Branch{std::move(trial), trialEnd});
        } else if (firstError.empty()) {
            firstError = trialError;
        }
    }
    if (successes.empty()) {
        error = firstError.empty() ? "no alternative in the pattern matches"
                                   : firstError;
        return false;
    }
    for (std::size_t i = 1; i < successes.size(); ++i) {
        if (!sameTokenEncoding(successes[0].context, successes[i].context)) {
            error = "pattern alternatives encode different instruction bits";
            return false;
        }
    }
    context = std::move(successes[0].context);
    nextPosition = successes[0].next;
    return true;
}

bool encodeConstructor(const ConstructorDef &constructor,
                       const DisplayBindings &displayBindings,
                       EncodeContext &context, const Index &index,
                       long long startPosition, long long &consumed,
                       int depth, std::string &error) {
    if (startPosition != 0) {
        error = "internal error: nested constructor must start at token 0";
        return false;
    }
    for (const auto &entry : displayBindings) {
        context.displayBindings[entry.first] = entry.second;
    }
    prepareImplicitAttachments(context, constructor, index);
    if (!applyDisplayInversion(context, constructor, error)) {
        return false;
    }
    // A `with` header constrains context fields for every nested constructor.
    // Merging it before the constructor pattern means a required but
    // unencodable context field fails here instead of silently producing
    // wrong bytes.
    if (!constructor.withHeader.empty()) {
        const auto block = index.withBlocks.find(constructor.withHeader);
        if (block != index.withBlocks.end() && block->second != nullptr &&
            block->second->pattern != nullptr) {
            long long blockNext = 0;
            if (!encodePattern(block->second->pattern, context, index, 0,
                               blockNext, depth + 1, error)) {
                error = "with-block context '" + constructor.withHeader +
                        "': " + error;
                return false;
            }
        }
    }
    if (constructor.pattern == nullptr) {
        error = "constructor has no bit pattern";
        return false;
    }
    long long next = 0;
    if (!encodePattern(constructor.pattern, context, index, 0, next, depth + 1,
                       error)) {
        return false;
    }
    if (!checkContiguous(context, error)) {
        return false;
    }
    if (context.slots.empty()) {
        error = "constructor does not encode any token bytes";
        return false;
    }
    consumed = static_cast<long long>(context.slots.size());
    return true;
}

// ---------------------------------------------------------------------------
// Token serialization
// ---------------------------------------------------------------------------

Endian effectiveEndian(const Spec &spec, const TokenDef &token) {
    if (token.hasExplicitEndian && token.endian != Endian::Unspecified) {
        return token.endian;
    }
    if (spec.endian != Endian::Unspecified) {
        return spec.endian;
    }
    return Endian::Little;
}

std::vector<unsigned char> serializeToken(const TokenSlot &slot,
                                          Endian endian) {
    std::vector<unsigned char> bytes;
    const std::vector<unsigned char> &source = slot.value;
    bytes.reserve(source.size());
    if (endian == Endian::Big) {
        for (std::size_t i = source.size(); i > 0; --i) {
            bytes.push_back(source[i - 1]);
        }
    } else {
        bytes = source;
    }
    return bytes;
}

// ---------------------------------------------------------------------------
// Line assembly
// ---------------------------------------------------------------------------

std::string stripComments(const std::string &line) {
    const std::string trimmed = trim(line);
    if (trimmed.empty()) {
        return std::string();
    }
    if (trimmed[0] == '#' ||
        (trimmed.size() >= 2 && trimmed[0] == '/' && trimmed[1] == '/')) {
        return std::string();
    }
    std::string out;
    bool inString = false;
    char quote = '\0';
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char c = line[i];
        if (inString) {
            out.push_back(c);
            if (c == '\\' && i + 1 < line.size()) {
                out.push_back(line[++i]);
            } else if (c == quote) {
                inString = false;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            inString = true;
            quote = c;
            out.push_back(c);
            continue;
        }
        if (c == '/' && i + 1 < line.size() && line[i + 1] == '/') {
            break;
        }
        // `#` is a comment when followed by whitespace or end of line.  It
        // remains an immediate prefix in Toy-style `#5` operands.
        if (c == '#' && (i + 1 >= line.size() ||
                         std::isspace(static_cast<unsigned char>(line[i + 1])) !=
                             0)) {
            break;
        }
        out.push_back(c);
    }
    return out;
}

bool isDirectiveLine(const std::string &line, std::string &directive) {
    const std::string trimmed = trim(line);
    if (trimmed.empty()) {
        return false;
    }
    if (trimmed[0] == '@') {
        directive = trimmed.substr(0, trimmed.find_first_of(" \t"));
        return true;
    }
    if (trimmed[0] == '.') {
        const std::string word = trimmed.substr(0, trimmed.find_first_of(" \t"));
        static const std::set<std::string> known = {
            ".text",  ".data",   ".section", ".rodata", ".bss",   ".byte",
            ".word",  ".long",   ".short",   ".quad",   ".align", ".balign",
            ".globl", ".global", ".type",    ".size",   ".file",  ".org",
            ".equ",   ".set",    ".include", ".macro",  ".endm",  ".if",
            ".else",  ".endif",  ".loc",     ".p2align"};
        if (known.count(lowerCopy(word)) != 0) {
            directive = word;
            return true;
        }
    }
    std::string word;
    for (char c : trimmed) {
        if (std::isspace(static_cast<unsigned char>(c)) != 0) {
            break;
        }
        word.push_back(c);
    }
    const std::string lower = lowerCopy(word);
    if (lower == "define" || lower == "attach" || lower == "macro" ||
        lower == "with") {
        directive = word;
        return true;
    }
    return false;
}

struct EncodedInstruction {
    const ConstructorDef *constructor = nullptr;
    EncodeContext context;
    int score = 0;
};

bool assembleTokens(const Index &index, const std::vector<LexToken> &tokens,
                    const std::string &line, EncodedInstruction &instruction,
                    std::string &error) {
    struct Candidate {
        const ConstructorDef *constructor = nullptr;
        EncodeContext context;
        int score = 0;
        int nestedScore = 0;
        std::size_t size = 0;
        std::size_t order = 0;
    };
    std::vector<Candidate> candidates;
    std::vector<std::string> considered;
    std::string firstEncodingError;
    const std::string mnemonic =
        tokens.empty() ? std::string() : tokens.front().text;

    for (const ConstructorDef *constructor : index.roots) {
        if (constructor == nullptr || constructor->unimpl) {
            continue;
        }
        const DisplayInfo display = describeDisplay(*constructor, index);
        if (!display.firstLiteral.empty() && !tokens.empty() &&
            !startsWithIgnoreCase(mnemonic, display.firstLiteral) &&
            !equalsIgnoreCase(mnemonic, display.firstLiteral)) {
            continue;
        }
        if (considered.size() < 16) {
            considered.push_back(candidateName(*constructor));
        }
        const std::vector<MatchResult> matches =
            matchDisplay(display, tokens, 8);
        for (const MatchResult &match : matches) {
            EncodeContext context;
            context.displayBindings = match.bindings;
            long long consumed = 0;
            std::string encodeError;
            if (!encodeConstructor(*constructor, match.bindings, context,
                                   index, 0, consumed, 0, encodeError)) {
                if (firstEncodingError.empty()) {
                    firstEncodingError = encodeError;
                }
                continue;
            }
            if (!checkCoverage(context, encodeError)) {
                if (firstEncodingError.empty()) {
                    firstEncodingError = encodeError;
                }
                continue;
            }
            Candidate candidate;
            candidate.constructor = constructor;
            candidate.context = std::move(context);
            candidate.score = match.score;
            candidate.nestedScore = candidate.context.nestedScore;
            candidate.size = encodedByteSize(candidate.context);
            const auto order = index.sourceOrder.find(constructor);
            candidate.order = order == index.sourceOrder.end()
                                  ? static_cast<std::size_t>(-1)
                                  : order->second;
            candidates.push_back(std::move(candidate));
        }
    }

    if (candidates.empty()) {
        error = "no constructor matches '" + line + "'";
        if (!firstEncodingError.empty()) {
            error = "cannot assemble '" + line + "': " + firstEncodingError;
        } else {
            if (considered.empty()) {
                for (const ConstructorDef *constructor : index.roots) {
                    if (constructor == nullptr || constructor->unimpl) {
                        continue;
                    }
                    considered.push_back(candidateName(*constructor));
                    if (considered.size() >= 12) {
                        break;
                    }
                }
            }
            if (!considered.empty()) {
                error += "; candidates: " + joinStrings(considered, ", ");
            }
        }
        return false;
    }

    std::stable_sort(candidates.begin(), candidates.end(),
                     [](const Candidate &a, const Candidate &b) {
                         if (a.score != b.score) {
                             return a.score > b.score;
                         }
                         if (a.nestedScore != b.nestedScore) {
                             return a.nestedScore > b.nestedScore;
                         }
                         if (a.size != b.size) {
                             return a.size < b.size;
                         }
                         return a.order < b.order;
                     });

    if (candidates.size() > 1) {
        const Candidate &best = candidates[0];
        for (std::size_t i = 1; i < candidates.size(); ++i) {
            const Candidate &other = candidates[i];
            if (other.score != best.score ||
                other.nestedScore != best.nestedScore ||
                other.size != best.size) {
                break;
            }
            if (!sameTokenEncoding(best.context, other.context)) {
                error = "ambiguous assembly '" + line + "': " +
                        candidateName(*best.constructor) + " or " +
                        candidateName(*other.constructor);
                return false;
            }
        }
    }

    Candidate &best = candidates.front();
    instruction.constructor = best.constructor;
    instruction.context = best.context;
    instruction.score = best.score;
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Public assembly entry points
// ---------------------------------------------------------------------------

std::string assemblyToJson(const AssemblyResult &result) {
    std::string out;
    out += "{\n";
    out += "  \"format\": \"llsynth-sleigh-assembly\",\n";
    out += "  \"version\": 1,\n";
    out += "  \"input\": ";
    writeJsonString(out, result.input);
    out += ",\n";
    out += "  \"valid\": true,\n";
    out += "  \"bytes\": ";
    writeJsonNumberArray(out, result.bytes);
    out += ",\n";
    out += "  \"hex\": ";
    writeJsonString(out, hexString(result.bytes));
    out += ",\n";
    out += "  \"instructions\": [";
    for (std::size_t i = 0; i < result.instructions.size(); ++i) {
        const AssembledInstruction &instruction = result.instructions[i];
        if (i != 0) {
            out += ",";
        }
        out += "\n    {\n";
        out += "      \"offset\": " + std::to_string(instruction.offset) +
               ",\n";
        out += "      \"size\": " + std::to_string(instruction.bytes.size()) +
               ",\n";
        out += "      \"table\": ";
        writeJsonString(out, instruction.table);
        out += ",\n";
        out += "      \"mnemonic\": ";
        writeJsonString(out, instruction.mnemonic);
        out += ",\n";
        out += "      \"display\": ";
        writeJsonString(out, instruction.display);
        out += ",\n";
        out += "      \"constructor\": ";
        writeJsonString(out, instruction.constructorSource);
        out += ",\n";
        out += "      \"bytes\": ";
        writeJsonNumberArray(out, instruction.bytes);
        out += ",\n";
        out += "      \"fields\": {";
        bool firstField = true;
        for (const auto &entry : instruction.fields) {
            if (!firstField) {
                out += ",";
            }
            firstField = false;
            out += "\n        ";
            writeJsonString(out, entry.first);
            out += ": ";
            out += std::to_string(entry.second);
        }
        if (!firstField) {
            out += "\n      ";
        }
        out += "}\n";
        out += "    }";
    }
    if (!result.instructions.empty()) {
        out += "\n  ";
    }
    out += "]\n}\n";
    return out;
}

bool assembleText(const Spec &spec, const std::string &text,
                  AssemblyResult &result, std::string &error) {
    result = AssemblyResult();
    result.input = text;
    if (text.find('\0') != std::string::npos) {
        error = std::string(kAssemblyFile) +
                ": assembly input contains a NUL byte";
        return false;
    }
    Index index(spec);
    std::istringstream stream(text);
    std::string rawLine;
    int lineNumber = 0;
    long long offset = 0;
    while (std::getline(stream, rawLine)) {
        ++lineNumber;
        if (!rawLine.empty() && rawLine.back() == '\r') {
            rawLine.pop_back();
        }
        const std::string line = stripComments(rawLine);
        if (trim(line).empty()) {
            continue;
        }
        const std::string location =
            std::string(kAssemblyFile) + ":" + std::to_string(lineNumber) +
            ": ";
        std::string directive;
        if (isDirectiveLine(line, directive)) {
            error = location + "assembly directives are not supported ('" +
                    directive + "')";
            result = AssemblyResult();
            result.input = text;
            return false;
        }
        std::vector<LexToken> tokens;
        std::string lexError;
        if (!lexText(line, true, tokens, lexError)) {
            error = location + lexError;
            result = AssemblyResult();
            result.input = text;
            return false;
        }
        if (tokens.empty()) {
            continue;
        }
        if (tokens.front().kind == LexToken::Kind::Punct) {
            error = location + "expected an instruction mnemonic";
            result = AssemblyResult();
            result.input = text;
            return false;
        }
        EncodedInstruction encoded;
        std::string lineError;
        if (!assembleTokens(index, tokens, trim(line), encoded, lineError)) {
            error = location + lineError;
            result = AssemblyResult();
            result.input = text;
            return false;
        }
        std::vector<unsigned char> bytes;
        std::string serializeError;
        bool serialized = true;
        for (const TokenSlot &slot : encoded.context.slots) {
            if (slot.definition == nullptr) {
                serializeError = "token has no definition";
                serialized = false;
                break;
            }
            const Endian endian = effectiveEndian(spec, *slot.definition);
            const std::vector<unsigned char> tokenBytes =
                serializeToken(slot, endian);
            bytes.insert(bytes.end(), tokenBytes.begin(), tokenBytes.end());
        }
        if (!serialized) {
            error = location + serializeError;
            result = AssemblyResult();
            result.input = text;
            return false;
        }
        if (bytes.empty()) {
            error = location + "constructor produced no bytes";
            result = AssemblyResult();
            result.input = text;
            return false;
        }
        AssembledInstruction instruction;
        instruction.offset = offset;
        instruction.table = encoded.constructor->table;
        instruction.display = encoded.constructor->display;
        instruction.mnemonic = encoded.constructor->mnemonic;
        instruction.constructorSource = encoded.constructor->source;
        instruction.bytes = bytes;
        instruction.fields = encoded.context.fieldValues;
        result.instructions.push_back(std::move(instruction));
        result.bytes.insert(result.bytes.end(), bytes.begin(), bytes.end());
        offset += static_cast<long long>(bytes.size());
    }
    error.clear();
    return true;
}

} // namespace sleigh

// ---------------------------------------------------------------------------
// C ABI
// ---------------------------------------------------------------------------

namespace {

std::string trimText(const std::string &text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end &&
           std::isspace(static_cast<unsigned char>(text[begin])) != 0) {
        ++begin;
    }
    while (end > begin &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string withoutQuotes(const std::string &text) {
    if (text.size() >= 2) {
        const char first = text.front();
        if ((first == '"' || first == '\'') && text.back() == first) {
            return text.substr(1, text.size() - 2);
        }
    }
    return text;
}

std::vector<std::string> splitIncludePaths(const std::string &text) {
    std::vector<std::string> paths;
    std::string current;
    const auto flush = [&]() {
        const std::string entry = trimText(current);
        current.clear();
        if (!entry.empty()) {
            paths.push_back(entry);
        }
    };
    for (char character : text) {
        if (character == ':' || character == '\n') {
            flush();
        } else {
            current.push_back(character);
        }
    }
    flush();
    return paths;
}

std::map<std::string, std::string> parseDefines(const std::string &text) {
    std::map<std::string, std::string> defines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line = trimText(
            text.substr(start, end == std::string::npos ? std::string::npos
                                                        : end - start));
        if (!line.empty() && line[0] != '#') {
            const std::size_t equals = line.find('=');
            if (equals == std::string::npos) {
                defines[line] = "";
            } else {
                const std::string name = trimText(line.substr(0, equals));
                const std::string value =
                    withoutQuotes(trimText(line.substr(equals + 1)));
                if (!name.empty()) {
                    defines[name] = value;
                }
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return defines;
}

template <typename Function>
const char *guarded(Function &&function) noexcept {
    try {
        return function();
    } catch (const std::exception &exception) {
        return sleigh::storeFailure(std::string("internal error: ") +
                                    exception.what());
    } catch (...) {
        return sleigh::storeFailure("internal error: unknown exception");
    }
}

} // namespace

extern "C" {

const char *llsynth_sleigh_assemble(const char *source, const char *filename,
                                    const char *include_paths,
                                    const char *defines,
                                    const char *assembly) {
    return guarded([&]() -> const char * {
        const std::string text = assembly ? assembly : "";
        if (text.find('\0') != std::string::npos) {
            return sleigh::storeFailure("assembly input contains a NUL byte");
        }
        const std::string file = filename ? filename : "";
        const std::vector<std::string> paths =
            splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            parseDefines(defines ? defines : "");
        sleigh::Spec spec;
        std::string error;
        if (!sleigh::loadSpec(source ? source : "", file, paths, macros, spec,
                              error)) {
            return sleigh::storeFailure(error);
        }
        sleigh::AssemblyResult result;
        if (!sleigh::assembleText(spec, text, result, error)) {
            return sleigh::storeFailure(error);
        }
        return sleigh::storeResult(sleigh::assemblyToJson(result));
    });
}

const char *llsynth_sleigh_assemble_file(const char *path,
                                         const char *include_paths,
                                         const char *defines,
                                         const char *assembly) {
    return guarded([&]() -> const char * {
        const std::string file = path ? path : "";
        if (file.empty()) {
            return sleigh::storeFailure("assemble_file: missing path");
        }
        const std::string text = assembly ? assembly : "";
        if (text.find('\0') != std::string::npos) {
            return sleigh::storeFailure("assembly input contains a NUL byte");
        }
        std::string source;
        std::string error;
        if (!sleigh::readInputFile(file, source, error)) {
            return sleigh::storeFailure(error);
        }
        const std::vector<std::string> paths =
            splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            parseDefines(defines ? defines : "");
        sleigh::Spec spec;
        if (!sleigh::loadSpec(source, file, paths, macros, spec, error)) {
            return sleigh::storeFailure(error);
        }
        sleigh::AssemblyResult result;
        if (!sleigh::assembleText(spec, text, result, error)) {
            return sleigh::storeFailure(error);
        }
        return sleigh::storeResult(sleigh::assemblyToJson(result));
    });
}

} // extern "C"
