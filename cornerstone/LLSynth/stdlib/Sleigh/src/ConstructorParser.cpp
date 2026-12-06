// Constructor, table, display, and with-block parsing for the SLEIGH companion.
//
// A constructor unit produced by Frontend.cpp looks like
//
//     [export] [table] ':' display 'is' bitpattern [ '[' ... ']' ] body
//
// where `body` is either a `{ ... }` p-code group or the `unimpl` keyword.
// The display portion stays flat (Frontend keeps paren/bracket text items
// before `is`), while the bit pattern and body have their delimiters nested
// into groups.
//
// A `with` unit is
//
//     'with' [id] ':' [bitpat] [ '[' ... ']' ] '{' declaration/constructor... '}'
//
// The top-level splitter stops at the with block's outer braces, so the body
// is split into grammar units again here and dispatched to the same parsers
// used at top level.  Nested constructors are additionally copied into
// Spec::constructors with ConstructorDef::withHeader set, so consumers do not
// have to walk both collections.
#include "SleighInternal.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace sleigh {
namespace {

bool isTextItem(const Item &item, const std::string &text) {
    return item.isText() && item.text == text;
}

bool isGroupKind(const Item &item, Group::Kind kind) {
    return item.isGroup() && item.group && item.group->kind == kind;
}

std::string trimmed(const std::string &text) {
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

// Diagnostics use the same `file:line:column: message` shape as the lexer and
// frontend so a caller can splice parser errors together unchanged.
std::string at(const Location &location, const std::string &message) {
    std::string text;
    if (!location.file.empty()) {
        text += location.file;
        text += ':';
    }
    text += std::to_string(location.line);
    text += ':';
    text += std::to_string(location.column);
    text += ": ";
    text += message;
    return text;
}

std::string flattenRange(const std::vector<Item> &items, size_t begin,
                         size_t end) {
    if (begin >= end || begin >= items.size()) {
        return std::string();
    }
    end = std::min(end, items.size());
    std::vector<Item> slice(items.begin() + static_cast<std::ptrdiff_t>(begin),
                            items.begin() + static_cast<std::ptrdiff_t>(end));
    return trimmed(flatten(slice));
}

std::string join(const std::vector<std::string> &parts,
                 const std::string &separator) {
    std::string text;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i != 0) {
            text += separator;
        }
        text += parts[i];
    }
    return text;
}

// Display print pieces keep quoted literals quoted in the lossless source, but
// the normalized display (like DomSLEIGH's `_normalize`) drops the delimiters.
std::string displayPiece(const Item &item) {
    std::string text = trimmed(flatten(item));
    if (item.isText() && text.size() >= 2 && text.front() == '"' &&
        text.back() == '"') {
        text = text.substr(1, text.size() - 2);
    }
    return text;
}

// DomSLEIGH-derived heuristic: the mnemonic is the first display piece and the
// remaining pieces are operand spellings.  Comma separators are not operands.
void describeDisplay(const std::vector<Item> &items, size_t begin, size_t end,
                     std::string &mnemonic,
                     std::vector<std::string> &operands) {
    mnemonic.clear();
    operands.clear();

    size_t first = end;
    for (size_t i = begin; i < end && i < items.size(); ++i) {
        if (!items[i].isText() || items[i].text.empty() ||
            items[i].text == ",") {
            continue;
        }
        mnemonic = displayPiece(items[i]);
        first = i;
        break;
    }
    if (first == end) {
        return;
    }
    for (size_t i = first + 1; i < end && i < items.size(); ++i) {
        if (items[i].isText() &&
            (items[i].text.empty() || items[i].text == ",")) {
            continue;
        }
        std::string spelling = displayPiece(items[i]);
        if (!spelling.empty()) {
            operands.push_back(std::move(spelling));
        }
    }
}

std::string constructorLabel(const ConstructorDef &constructor) {
    if (!constructor.mnemonic.empty()) {
        return constructor.mnemonic;
    }
    if (!constructor.display.empty()) {
        return constructor.display;
    }
    return "<unnamed>";
}

bool hasTable(const Spec &spec, const std::string &name) {
    for (const TableDef &table : spec.tables) {
        if (table.name == name) {
            return true;
        }
    }
    return false;
}

void registerTable(Spec &spec, const std::string &name,
                   const Location &location) {
    if (name.empty() || hasTable(spec, name)) {
        return;
    }
    TableDef table;
    table.name = name;
    table.location = location;
    spec.tables.push_back(std::move(table));
}

// ---------------------------------------------------------------------------
// With-block body splitting
// ---------------------------------------------------------------------------

enum class BodyUnitKind { Declaration, Attachment, Macro, With, Constructor };

BodyUnitKind classifyHead(const std::string &head) {
    if (head == "define") {
        return BodyUnitKind::Declaration;
    }
    if (head == "attach") {
        return BodyUnitKind::Attachment;
    }
    if (head == "macro") {
        return BodyUnitKind::Macro;
    }
    if (head == "with") {
        return BodyUnitKind::With;
    }
    return BodyUnitKind::Constructor;
}

// Index of the top-level ';' that terminates a declaration, or `count`.
size_t findSemicolon(const std::vector<Item> &body, size_t start) {
    for (size_t i = start; i < body.size(); ++i) {
        if (isTextItem(body[i], ";")) {
            return i;
        }
    }
    return body.size();
}

// One past the top-level brace group that terminates a macro or with block,
// or `count` when the body is truncated.
size_t findBraceTerminator(const std::vector<Item> &body, size_t start) {
    for (size_t i = start; i < body.size(); ++i) {
        if (isGroupKind(body[i], Group::Kind::Brace)) {
            return i + 1;
        }
    }
    return body.size();
}

// One past the last item of a nested constructor: its p-code group after
// `is`, or a trailing `unimpl`.  Delimiters before `is` belong to the display
// and must not terminate the unit; a brace after `is` is always the body.
size_t findConstructorTerminator(const std::vector<Item> &body, size_t start) {
    bool seenIs = false;
    for (size_t i = start; i < body.size(); ++i) {
        const Item &item = body[i];
        if (item.isText()) {
            const std::string &text = item.text;
            if (text == "is") {
                seenIs = true;
                continue;
            }
            if (seenIs && text == "unimpl") {
                // `unimpl` may also name a pattern operand; let a following
                // body brace disambiguate, as the grammar does.
                size_t look = i + 1;
                while (look < body.size() && isTextItem(body[look], ";")) {
                    ++look;
                }
                if (look < body.size() &&
                    isGroupKind(body[look], Group::Kind::Brace)) {
                    continue;
                }
                return i + 1;
            }
            if (seenIs && i > start && text == ":") {
                // A new display cannot start before the previous constructor
                // has a body: the previous construct is malformed.  Stop here
                // so the caller reports it instead of swallowing the next
                // constructor.
                return i;
            }
            continue;
        }
        if (seenIs && isGroupKind(item, Group::Kind::Brace)) {
            return i + 1;
        }
    }
    return body.size();
}

} // namespace

bool parseConstructor(const Unit &unit, Spec &spec, std::string &error) {
    error.clear();
    const std::vector<Item> &items = unit.items;
    if (items.empty() || !items[0].isText()) {
        return false;
    }

    // Units owned by the other top-level parsers.
    const std::string &head = items[0].text;
    if (head == "macro" || head == "with" || head == "define" ||
        head == "attach") {
        return false;
    }

    // `is` is only a separator when it is a standalone text item; quoted
    // printable `"is"` keeps its delimiters and grouped text is never scanned.
    size_t isIndex = items.size();
    for (size_t i = 0; i < items.size(); ++i) {
        if (isTextItem(items[i], "is")) {
            isIndex = i;
            break;
        }
    }
    if (isIndex == items.size()) {
        return false;
    }

    bool exported = false;
    size_t headBegin = 0;
    if (isTextItem(items[0], "export")) {
        exported = true;
        headBegin = 1;
    }

    size_t colon = items.size();
    for (size_t i = headBegin; i < isIndex; ++i) {
        if (isTextItem(items[i], ":")) {
            colon = i;
            break;
        }
    }
    if (colon == items.size()) {
        error = at(unit.location, "constructor display is missing ':'");
        return false;
    }

    ConstructorDef constructor;
    constructor.exported = exported;
    constructor.location = unit.location;
    constructor.source = trimmed(flatten(items));

    if (colon > headBegin) {
        constructor.table = flattenRange(items, headBegin, colon);
        if (constructor.table.empty()) {
            error = at(unit.location, "constructor has an empty table name");
            return false;
        }
    }

    const size_t displayBegin = colon + 1;
    std::vector<std::string> pieces;
    for (size_t i = displayBegin; i < isIndex; ++i) {
        std::string piece = displayPiece(items[i]);
        if (!piece.empty()) {
            pieces.push_back(std::move(piece));
        }
    }
    constructor.display = join(pieces, " ");
    describeDisplay(items, displayBegin, isIndex, constructor.mnemonic,
                    constructor.operands);

    // Body: the first top-level brace group after `is`, or `unimpl`.
    size_t bodyIndex = items.size();
    for (size_t i = isIndex + 1; i < items.size(); ++i) {
        if (isGroupKind(items[i], Group::Kind::Brace)) {
            bodyIndex = i;
            break;
        }
    }

    size_t tail = items.size();
    while (tail > isIndex + 1 && isTextItem(items[tail - 1], ";")) {
        --tail;
    }

    bool unimpl = false;
    size_t patternEnd = bodyIndex;
    if (bodyIndex == items.size()) {
        if (tail > isIndex + 1 && isTextItem(items[tail - 1], "unimpl")) {
            unimpl = true;
            patternEnd = tail - 1;
        } else {
            error = at(unit.location,
                       "constructor '" + constructorLabel(constructor) +
                           "' has no p-code body or 'unimpl'");
            return false;
        }
    }

    // An optional `[ ... ]` context block separates the pattern from the body.
    size_t bracket = items.size();
    for (size_t i = isIndex + 1; i < patternEnd; ++i) {
        if (isGroupKind(items[i], Group::Kind::Bracket)) {
            bracket = i;
            break;
        }
    }
    const size_t patternStop = (bracket < patternEnd) ? bracket : patternEnd;
    if (patternStop <= isIndex + 1) {
        error = at(unit.location,
                   "constructor '" + constructorLabel(constructor) +
                       "' has an empty bit pattern");
        return false;
    }

    std::vector<Item> patternItems(
        items.begin() + static_cast<std::ptrdiff_t>(isIndex + 1),
        items.begin() + static_cast<std::ptrdiff_t>(patternStop));
    std::string patternError;
    if (!parsePattern(patternItems, constructor.pattern, patternError)) {
        error = at(unit.location, "constructor '" +
                                      constructorLabel(constructor) + "': " +
                                      (patternError.empty() ? "invalid bit pattern"
                                                            : patternError));
        return false;
    }

    if (bracket < items.size() && items[bracket].group) {
        std::string contextError;
        if (!parsePcodeItems(items[bracket].group->items,
                             constructor.disassembly, contextError)) {
            error = at(unit.location, "constructor '" +
                                          constructorLabel(constructor) +
                                          "' context block: " +
                                          (contextError.empty()
                                               ? "invalid statement"
                                               : contextError));
            return false;
        }
    }

    if (unimpl) {
        constructor.unimpl = true;
        constructor.semantics.clear();
    } else {
        std::string semanticError;
        if (!parsePcodeBlock(items[bodyIndex].group, constructor.semantics,
                             semanticError)) {
            error = at(unit.location, "constructor '" +
                                          constructorLabel(constructor) +
                                          "': " +
                                          (semanticError.empty()
                                               ? "invalid p-code body"
                                               : semanticError));
            return false;
        }
    }

    registerTable(spec, constructor.table, unit.location);
    spec.constructors.push_back(std::move(constructor));
    return true;
}

bool parseWithBlock(const Unit &unit, Spec &spec, std::string &error) {
    error.clear();
    const std::vector<Item> &items = unit.items;
    if (items.empty() || !isTextItem(items[0], "with")) {
        return false;
    }

    size_t braceIndex = items.size();
    for (size_t i = 1; i < items.size(); ++i) {
        if (isGroupKind(items[i], Group::Kind::Brace)) {
            braceIndex = i;
            break;
        }
    }
    if (braceIndex == items.size() || !items[braceIndex].group) {
        error = at(unit.location, "with block is missing its '{ ... }' body");
        return false;
    }

    std::vector<Item> headerItems(
        items.begin() + 1, items.begin() + static_cast<std::ptrdiff_t>(braceIndex));
    const std::string header = trimmed(flatten(headerItems));

    size_t colon = headerItems.size();
    for (size_t i = 0; i < headerItems.size(); ++i) {
        if (isTextItem(headerItems[i], ":")) {
            colon = i;
            break;
        }
    }
    if (colon == headerItems.size()) {
        error = at(unit.location, "with block header is missing ':'");
        return false;
    }

    WithBlock block;
    block.header = header;
    block.source = trimmed(flatten(items));
    block.location = unit.location;

    std::vector<Item> patternItems;
    for (size_t i = colon + 1; i < headerItems.size(); ++i) {
        // The optional context block is not part of the bit pattern.
        if (isGroupKind(headerItems[i], Group::Kind::Bracket)) {
            continue;
        }
        patternItems.push_back(headerItems[i]);
    }
    if (!patternItems.empty()) {
        std::string patternError;
        if (!parsePattern(patternItems, block.pattern, patternError)) {
            error = at(unit.location, "with block pattern: " +
                                          (patternError.empty()
                                               ? std::string("invalid bit pattern")
                                               : patternError));
            return false;
        }
    }

    spec.withBlocks.push_back(std::move(block));
    const size_t blockIndex = spec.withBlocks.size() - 1;
    const size_t firstConstructor = spec.constructors.size();

    std::string bodyError;
    if (!parseWithBody(header, items[braceIndex].group->items, unit.location,
                       spec, bodyError)) {
        error = bodyError.empty() ? at(unit.location, "malformed with block body")
                                  : bodyError;
        return false;
    }

    // parseWithBody appends to Spec::withBlocks for nested with blocks, which
    // may reallocate the vector, so re-fetch the stored block by index.
    WithBlock &stored = spec.withBlocks[blockIndex];
    stored.constructors.reserve(spec.constructors.size() - firstConstructor);
    for (size_t i = firstConstructor; i < spec.constructors.size(); ++i) {
        ConstructorDef &nested = spec.constructors[i];
        if (nested.withHeader.empty()) {
            nested.withHeader = header;
        }
        stored.constructors.push_back(nested);
    }
    return true;
}

bool parseWithBody(const std::string &header, const std::vector<Item> &body,
                   const Location &location, Spec &spec, std::string &error) {
    error.clear();
    const size_t count = body.size();
    size_t index = 0;

    while (index < count) {
        const size_t start = index;

        // Stray separators between constructs.
        if (isTextItem(body[index], ";")) {
            ++index;
            continue;
        }
        if (!body[index].isText()) {
            // A bare group cannot start a declaration or constructor.  Keep it
            // for round-tripping rather than failing the whole file.
            std::string raw = trimmed(flatten(body[index]));
            if (!raw.empty()) {
                spec.rawDefinitions.push_back(std::move(raw));
            }
            ++index;
            continue;
        }

        const BodyUnitKind kind = classifyHead(body[index].text);
        size_t end = count;
        switch (kind) {
        case BodyUnitKind::Declaration:
        case BodyUnitKind::Attachment: {
            const size_t semicolon = findSemicolon(body, index);
            end = semicolon;
            Unit unit;
            unit.location = location;
            unit.items.assign(
                body.begin() + static_cast<std::ptrdiff_t>(index),
                body.begin() + static_cast<std::ptrdiff_t>(end));

            std::string localError;
            bool ok = false;
            if (kind == BodyUnitKind::Attachment) {
                ok = parseAttachment(unit, spec, localError);
            } else {
                ok = parseDeclaration(unit, spec, localError);
            }
            if (!ok) {
                // Unmodelled declarations are preserved instead of failing.
                std::string raw = trimmed(flatten(unit.items));
                if (!raw.empty()) {
                    spec.rawDefinitions.push_back(std::move(raw));
                }
            }
            index = (semicolon < count) ? semicolon + 1 : count;
            break;
        }
        case BodyUnitKind::Macro: {
            end = findBraceTerminator(body, index);
            Unit unit;
            unit.location = location;
            unit.items.assign(
                body.begin() + static_cast<std::ptrdiff_t>(index),
                body.begin() + static_cast<std::ptrdiff_t>(end));

            std::string localError;
            if (!parseMacro(unit, spec, localError)) {
                std::string raw = trimmed(flatten(unit.items));
                if (!raw.empty()) {
                    spec.rawDefinitions.push_back(std::move(raw));
                }
            }
            index = end;
            break;
        }
        case BodyUnitKind::With: {
            end = findBraceTerminator(body, index);
            Unit unit;
            unit.location = location;
            unit.items.assign(
                body.begin() + static_cast<std::ptrdiff_t>(index),
                body.begin() + static_cast<std::ptrdiff_t>(end));

            std::string localError;
            if (!parseWithBlock(unit, spec, localError)) {
                error = localError.empty()
                            ? at(location, "malformed nested with block")
                            : localError;
                return false;
            }
            index = end;
            break;
        }
        case BodyUnitKind::Constructor: {
            end = findConstructorTerminator(body, index);
            Unit unit;
            unit.location = location;
            unit.items.assign(
                body.begin() + static_cast<std::ptrdiff_t>(index),
                body.begin() + static_cast<std::ptrdiff_t>(end));

            const size_t before = spec.constructors.size();
            std::string localError;
            if (!parseConstructor(unit, spec, localError)) {
                if (!localError.empty()) {
                    // A constructor-shaped unit that fails to parse is a real
                    // structural error; report it rather than hiding it.
                    error = localError;
                    return false;
                }
                std::string raw = trimmed(flatten(unit.items));
                if (!raw.empty()) {
                    spec.rawDefinitions.push_back(std::move(raw));
                }
            } else if (spec.constructors.size() > before && !header.empty()) {
                ConstructorDef &created = spec.constructors[before];
                if (created.withHeader.empty()) {
                    created.withHeader = header;
                }
            }
            index = end;
            break;
        }
        }

        // Never loop forever on a construct that consumed nothing.
        if (index <= start) {
            index = start + 1;
        }
    }
    return true;
}

} // namespace sleigh
