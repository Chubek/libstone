// Lossless grouping and top-level unit splitting.
//
// This is a direct port of DomSLEIGH's `slaspec_parser.py` algorithms:
// delimiters are nested into Group items, then the stream is split into the
// grammar units `definition`, `macrodef`, `withblock`, and `constructorlike`.
// Constructor displays keep their `()`/`[]` pieces as nested groups (needed by
// `immI(rs1)`-style displays), and pattern delimiters after `is` are grouped the
// same way.
#include "SleighInternal.hpp"

#include <string>
#include <vector>

namespace sleigh {
namespace {

bool isOpenOperator(const std::string &text) {
    return text == "(" || text == "[" || text == "{";
}

bool isCloseOperator(const std::string &text) {
    return text == ")" || text == "]" || text == "}";
}

bool closingFor(const std::string &open, std::string &close) {
    if (open == "(") {
        close = ")";
    } else if (open == "[") {
        close = "]";
    } else if (open == "{") {
        close = "}";
    } else {
        return false;
    }
    return true;
}

Group::Kind groupKindFor(const std::string &open) {
    if (open == "[") {
        return Group::Kind::Bracket;
    }
    if (open == "{") {
        return Group::Kind::Brace;
    }
    return Group::Kind::Paren;
}

std::string describeLocation(const Location &location) {
    std::string text;
    if (!location.file.empty()) {
        text += location.file;
        text += ':';
    }
    text += std::to_string(location.line);
    text += ':';
    text += std::to_string(location.column);
    return text;
}

std::string describeToken(const Token &token) {
    std::string text;
    if (!token.location.file.empty()) {
        text += token.location.file;
        text += ':';
    }
    text += std::to_string(token.location.line);
    text += ':';
    text += std::to_string(token.location.column);
    return text;
}

std::string tokenSpelling(const Token &token) {
    // Strings keep their original quoting so downstream stages can tell a
    // string literal (`attach names`) from a bare identifier.
    return token.kind == TokenKind::String ? token.raw : token.text;
}

Item textItem(const std::string &text) {
    Item item;
    item.kind = Item::Kind::Text;
    item.text = text;
    return item;
}

Item groupItem(const std::shared_ptr<Group> &group) {
    Item item;
    item.kind = Item::Kind::Group;
    item.group = group;
    return item;
}

class UnitParser {
public:
    UnitParser(const std::vector<Token> &tokens, size_t limit,
               std::string &error)
        : tokens_(tokens), limit_(limit), error_(error) {}

    bool run(std::vector<Unit> &out) {
        size_t index = 0;
        while (index < limit_) {
            TokenKind kind = tokens_[index].kind;
            if (kind == TokenKind::End) {
                break;
            }
            if (kind == TokenKind::Preprocessor || kind == TokenKind::Comment) {
                ++index;
                continue;
            }

            Unit unit;
            unit.location = tokens_[index].location;
            size_t start = index;
            if (!parseUnit(index, unit)) {
                return false;
            }
            if (index == start) {
                // Defensive: never loop on a construct that consumed nothing.
                ++index;
            }
            if (!unit.items.empty()) {
                out.push_back(std::move(unit));
            }
        }
        return true;
    }

private:
    bool atEnd(size_t index, size_t limit) const {
        return index >= limit || index >= tokens_.size() ||
               tokens_[index].kind == TokenKind::End;
    }

    Item atom(size_t index) const {
        return textItem(tokenSpelling(tokens_[index]));
    }

    bool parseUnit(size_t &index, Unit &unit) {
        const std::string head = tokenSpelling(tokens_[index]);
        if (head == "define") {
            return parseDefinition(index, unit.items);
        }
        if (head == "macro") {
            return parseMacro(index, unit.items);
        }
        if (head == "with") {
            return parseWith(index, unit.items);
        }
        return parseConstructorLike(index, unit.items);
    }

    bool consumeNoise(size_t &index, size_t limit) {
        if (index < limit &&
            (tokens_[index].kind == TokenKind::Preprocessor ||
             tokens_[index].kind == TokenKind::Comment)) {
            ++index;
            return true;
        }
        return false;
    }

    bool parseGroup(size_t &index, size_t limit,
                    std::shared_ptr<Group> &out, bool allowPartial) {
        const Token &openToken = tokens_[index];
        const std::string open = openToken.text;
        std::string close;
        if (!closingFor(open, close)) {
            error_ = "expected an opening delimiter at " +
                     describeToken(openToken);
            return false;
        }

        auto group = std::make_shared<Group>();
        group->kind = groupKindFor(open);
        ++index;

        while (!atEnd(index, limit)) {
            if (consumeNoise(index, limit)) {
                continue;
            }
            const std::string text = tokenSpelling(tokens_[index]);
            if (text == close) {
                ++index;
                out = std::move(group);
                return true;
            }
            if (isOpenOperator(text)) {
                std::shared_ptr<Group> inner;
                if (!parseGroup(index, limit, inner, allowPartial)) {
                    return false;
                }
                group->items.push_back(groupItem(inner));
                continue;
            }
            if (isCloseOperator(text)) {
                if (!allowPartial) {
                    error_ = "unexpected '" + text + "' at " +
                             describeToken(tokens_[index]);
                    return false;
                }
                // Tolerated inside a with-block body, where display print
                // pieces may contain unbalanced brackets.
                group->items.push_back(atom(index));
                ++index;
                continue;
            }
            group->items.push_back(atom(index));
            ++index;
        }

        if (allowPartial) {
            out = std::move(group);
            return true;
        }
        error_ = "unbalanced '" + open + "' at " + describeToken(openToken);
        return false;
    }

    bool parseDefinition(size_t &index, std::vector<Item> &items) {
        const Token &startToken = tokens_[index];
        while (!atEnd(index, limit_)) {
            if (consumeNoise(index, limit_)) {
                continue;
            }
            const std::string text = tokenSpelling(tokens_[index]);
            if (text == ";") {
                ++index;
                return true;
            }
            if (isOpenOperator(text)) {
                std::shared_ptr<Group> group;
                if (!parseGroup(index, limit_, group, false)) {
                    return false;
                }
                items.push_back(groupItem(group));
                continue;
            }
            if (isCloseOperator(text)) {
                error_ = "unexpected '" + text + "' at " +
                         describeToken(tokens_[index]);
                return false;
            }
            items.push_back(atom(index));
            ++index;
        }
        error_ = "unterminated declaration starting at " +
                 describeToken(startToken);
        return false;
    }

    bool parseMacro(size_t &index, std::vector<Item> &items) {
        const Token &startToken = tokens_[index];
        while (!atEnd(index, limit_)) {
            if (consumeNoise(index, limit_)) {
                continue;
            }
            const std::string text = tokenSpelling(tokens_[index]);
            if (text == "{") {
                std::shared_ptr<Group> body;
                if (!parseGroup(index, limit_, body, false)) {
                    return false;
                }
                items.push_back(groupItem(body));
                return true;
            }
            if (isOpenOperator(text)) {
                std::shared_ptr<Group> group;
                if (!parseGroup(index, limit_, group, false)) {
                    return false;
                }
                items.push_back(groupItem(group));
                continue;
            }
            if (isCloseOperator(text)) {
                error_ = "unexpected '" + text + "' at " +
                         describeToken(tokens_[index]);
                return false;
            }
            items.push_back(atom(index));
            ++index;
        }
        error_ = "unterminated macro starting at " +
                 describeToken(startToken);
        return false;
    }

    bool parseWith(size_t &index, std::vector<Item> &items) {
        const Token &startToken = tokens_[index];
        items.push_back(atom(index)); // `with`
        ++index;

        while (!atEnd(index, limit_)) {
            if (consumeNoise(index, limit_)) {
                continue;
            }
            const std::string text = tokenSpelling(tokens_[index]);
            if (text == "{") {
                size_t close = findMatchingBrace(index);
                if (close == std::string::npos) {
                    error_ = "unbalanced '{' at " +
                             describeToken(tokens_[index]);
                    return false;
                }
                auto body = std::make_shared<Group>();
                body->kind = Group::Kind::Brace;
                size_t cursor = index + 1;
                if (!groupRange(cursor, close, body->items)) {
                    return false;
                }
                items.push_back(groupItem(body));
                index = close + 1;
                return true;
            }
            if (isOpenOperator(text)) {
                std::shared_ptr<Group> group;
                if (!parseGroup(index, limit_, group, false)) {
                    return false;
                }
                items.push_back(groupItem(group));
                continue;
            }
            if (isCloseOperator(text)) {
                error_ = "unexpected '" + text + "' at " +
                         describeToken(tokens_[index]);
                return false;
            }
            items.push_back(atom(index));
            ++index;
        }
        error_ = "unterminated with block starting at " +
                 describeToken(startToken);
        return false;
    }

    bool parseConstructorLike(size_t &index, std::vector<Item> &items) {
        bool seenIs = false;
        while (!atEnd(index, limit_)) {
            if (consumeNoise(index, limit_)) {
                continue;
            }
            const std::string text = tokenSpelling(tokens_[index]);

            if (text == "{" && seenIs) {
                std::shared_ptr<Group> body;
                if (!parseGroup(index, limit_, body, false)) {
                    return false;
                }
                items.push_back(groupItem(body));
                return true;
            }

            if (text == ";" && seenIs) {
                // After `is`, a semicolon separates bit-pattern alternatives.
                // It only ends the unit when no continuation brace follows.
                items.push_back(atom(index));
                size_t lookahead = index + 1;
                bool continuation = false;
                while (!atEnd(lookahead, limit_)) {
                    const std::string next = tokenSpelling(tokens_[lookahead]);
                    if (next == "{" || next == "unimpl") {
                        continuation = true;
                        break;
                    }
                    if (next == "is" || next == "define" || next == "macro" ||
                        next == "with") {
                        break;
                    }
                    ++lookahead;
                }
                ++index;
                if (!continuation) {
                    return true;
                }
                continue;
            }

            if (text == ";" && !seenIs) {
                // An otherwise unmodelled top-level statement.  Terminate it
                // here rather than swallowing following constructors.
                ++index;
                return true;
            }

            if (isOpenOperator(text)) {
                // Display pieces such as `immI(rs1)` or `foo[bar]` rely on
                // nested groups, both before and after `is`.
                std::shared_ptr<Group> group;
                if (!parseGroup(index, limit_, group, !seenIs)) {
                    return false;
                }
                items.push_back(groupItem(group));
                continue;
            }

            if (isCloseOperator(text)) {
                // A stray closer before `is` belongs to the display text;
                // after `is` it is preserved verbatim as well.
                items.push_back(atom(index));
                ++index;
                continue;
            }

            if (text == "unimpl" && seenIs) {
                items.push_back(atom(index));
                ++index;
                return true;
            }

            if (text == "is") {
                seenIs = true;
            }
            items.push_back(atom(index));
            ++index;
        }

        // Running out of tokens is tolerated: the unit is preserved so that a
        // later parser can report a more precise diagnostic.
        return true;
    }

    bool groupRange(size_t &index, size_t limit, std::vector<Item> &items) {
        while (!atEnd(index, limit)) {
            if (consumeNoise(index, limit)) {
                continue;
            }
            const std::string text = tokenSpelling(tokens_[index]);
            if (isOpenOperator(text)) {
                std::shared_ptr<Group> group;
                if (!parseGroup(index, limit, group, true)) {
                    return false;
                }
                items.push_back(groupItem(group));
                continue;
            }
            items.push_back(atom(index));
            ++index;
        }
        return true;
    }

    size_t findMatchingBrace(size_t open) const {
        int depth = 0;
        for (size_t index = open; index < limit_; ++index) {
            if (tokens_[index].kind == TokenKind::End) {
                break;
            }
            const std::string text = tokenSpelling(tokens_[index]);
            if (text == "{") {
                ++depth;
            } else if (text == "}") {
                --depth;
                if (depth == 0) {
                    return index;
                }
            }
        }
        return std::string::npos;
    }

    const std::vector<Token> &tokens_;
    size_t limit_;
    std::string &error_;
};

std::string flattenItem(const Item &item);

std::string flattenGroup(const Group &group) {
    const char *open = "(";
    const char *close = ")";
    if (group.kind == Group::Kind::Bracket) {
        open = "[";
        close = "]";
    } else if (group.kind == Group::Kind::Brace) {
        open = "{";
        close = "}";
    }
    std::string text(open);
    for (size_t i = 0; i < group.items.size(); ++i) {
        if (i != 0) {
            text.push_back(' ');
        }
        text += flattenItem(group.items[i]);
    }
    text += close;
    return text;
}

std::string flattenItem(const Item &item) {
    if (item.isGroup() && item.group) {
        return flattenGroup(*item.group);
    }
    return item.text;
}

std::string trimCopy(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' ||
                           text[begin] == '\r' || text[begin] == '\n')) {
        ++begin;
    }
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                           text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    return text.substr(begin, end - begin);
}

} // namespace

std::string flatten(const Item &item) {
    return flattenItem(item);
}

std::string flatten(const std::vector<Item> &items, const char *separator) {
    const std::string joiner = separator ? separator : " ";
    std::string text;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i != 0) {
            text += joiner;
        }
        text += flattenItem(items[i]);
    }
    return text;
}

std::vector<std::string> words(const std::vector<Item> &items) {
    std::vector<std::string> result;
    result.reserve(items.size());
    for (const Item &item : items) {
        result.push_back(flattenItem(item));
    }
    return result;
}

std::shared_ptr<Group> firstGroup(const std::vector<Item> &items,
                                  Group::Kind kind) {
    for (const Item &item : items) {
        if (item.isGroup() && item.group && item.group->kind == kind) {
            return item.group;
        }
    }
    return nullptr;
}

std::vector<std::shared_ptr<Group>> allGroups(const std::vector<Item> &items,
                                              Group::Kind kind) {
    std::vector<std::shared_ptr<Group>> result;
    for (const Item &item : items) {
        if (item.isGroup() && item.group && item.group->kind == kind) {
            result.push_back(item.group);
        }
    }
    return result;
}

std::vector<std::string> groupWords(const std::shared_ptr<Group> &group,
                                    const std::string &skip) {
    std::vector<std::string> result;
    if (!group) {
        return result;
    }
    for (const Item &item : group->items) {
        std::string text = trimCopy(flattenItem(item));
        if (text.empty() || text == skip) {
            continue;
        }
        result.push_back(std::move(text));
    }
    return result;
}

// Macro definitions are structurally parsed here: `macro name(args) { body }`.
// The statements themselves belong to the p-code parser.  This lives in the
// frontend file because no other translation unit implements it and the
// top-level dispatcher in Api.cpp calls it unconditionally.
bool parseMacro(const Unit &unit, Spec &spec, std::string &error) {
    error.clear();
    if (unit.items.empty() || !unit.items[0].isText() ||
        unit.items[0].text != "macro") {
        return false;
    }
    if (unit.items.size() < 2 || !unit.items[1].isText()) {
        error = "malformed macro definition at " +
                describeLocation(unit.location);
        return false;
    }

    MacroDef macro;
    macro.name = unit.items[1].text;
    macro.location = unit.location;
    macro.source = flatten(unit.items);

    std::shared_ptr<Group> body;
    for (const Item &item : unit.items) {
        if (!item.isGroup() || !item.group) {
            continue;
        }
        if (item.group->kind == Group::Kind::Paren &&
            macro.arguments.empty()) {
            macro.arguments = groupWords(item.group);
        } else if (item.group->kind == Group::Kind::Brace && !body) {
            body = item.group;
        }
    }

    if (!body) {
        error = "macro '" + macro.name + "' is missing its body at " +
                describeLocation(unit.location);
        return false;
    }
    if (!parsePcodeBlock(body, macro.statements, error)) {
        return false;
    }

    spec.macros.push_back(std::move(macro));
    return true;
}

bool parseUnits(const std::vector<Token> &tokens, std::vector<Unit> &out,
                std::vector<std::string> &includes, std::string &error) {
    out.clear();
    error.clear();
    // Api.cpp derives @include targets from the raw source, so this stage
    // always returns an empty list.
    includes.clear();

    size_t limit = tokens.size();
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].kind == TokenKind::End) {
            limit = i;
            break;
        }
    }

    UnitParser parser(tokens, limit, error);
    return parser.run(out);
}

} // namespace sleigh
