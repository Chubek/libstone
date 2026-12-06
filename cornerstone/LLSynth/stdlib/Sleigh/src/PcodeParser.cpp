// SLEIGH p-code semantics, disassembly-action, and bit-pattern parsing.
//
// Grammar references (all ported here):
//   .info/ghidra-antlr/SemanticParser.g   statement and expression grammar
//   .info/ghidra-antlr/SemanticLexer.g    signed/float operator spellings
//   .info/ghidra-antlr/SleighParser.g     pequation and ctxstmt rules
//   .info/domsleigh/src/domsleigh/pcode_ast.py
//   .info/domsleigh/src/domsleigh/pattern_ast.py
//
// The frontend hands this file *lossless* `Item` lists: parentheses, brackets,
// and braces are already nested `Group` nodes, so only operator precedence and
// top-level statement splitting remain.  Nothing here throws: failures are
// reported through `std::string &error` so the C ABI stays exception-free.

#include "SleighInternal.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace sleigh {
namespace {

using ItemList = std::vector<Item>;

// ---------------------------------------------------------------------------
// Small textual helpers
// ---------------------------------------------------------------------------

bool isDigitChar(char c) { return c >= '0' && c <= '9'; }

bool isIdentifierStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           c == '.';
}

// SLEIGH identifiers are `[A-Za-z_.][A-Za-z0-9_.]*`.  A lone run of dots is
// the ellipsis token, never an identifier.
bool isIdentifierText(const std::string &text) {
    if (text.empty() || !isIdentifierStart(text[0]))
        return false;
    bool allDots = true;
    for (char c : text) {
        if (!isIdentifierStart(c) && !isDigitChar(c))
            return false;
        if (c != '.')
            allDots = false;
    }
    return !allDots;
}

int hexDigitValue(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F')
        return 10 + (c - 'A');
    return -1;
}

// Parses a DEC_INT, HEX_INT (`0x...`), or BIN_INT (`0b...`) spelling.  The
// lexer keeps integer spelling in `Item::text`, so this is the only place
// that decides what is a literal.
bool parseIntLiteral(const std::string &text, long long &out) {
    if (text.empty())
        return false;
    unsigned long long value = 0;
    std::size_t index = 0;
    if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        index = 2;
        for (; index < text.size(); ++index) {
            int digit = hexDigitValue(text[index]);
            if (digit < 0)
                return false;
            value = value * 16u + static_cast<unsigned>(digit);
        }
    } else if (text.size() > 2 && text[0] == '0' &&
               (text[1] == 'b' || text[1] == 'B')) {
        index = 2;
        for (; index < text.size(); ++index) {
            if (text[index] != '0' && text[index] != '1')
                return false;
            value = value * 2u + static_cast<unsigned>(text[index] - '0');
        }
    } else {
        for (; index < text.size(); ++index) {
            if (!isDigitChar(text[index]))
                return false;
            value = value * 10u + static_cast<unsigned>(text[index] - '0');
        }
    }
    out = static_cast<long long>(value);
    return true;
}

std::string trim(const std::string &text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && (text[begin] == ' ' || text[begin] == '\t' ||
                           text[begin] == '\n' || text[begin] == '\r'))
        ++begin;
    while (end > begin && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                           text[end - 1] == '\n' || text[end - 1] == '\r'))
        --end;
    return text.substr(begin, end - begin);
}

// Human-readable rendering of one item, used in diagnostics only.
std::string describe(const Item &item) {
    if (item.isGroup()) {
        const Group *group = item.group.get();
        if (group) {
            switch (group->kind) {
            case Group::Kind::Paren:
                return "parenthesised group";
            case Group::Kind::Bracket:
                return "bracketed group";
            case Group::Kind::Brace:
                return "braced group";
            }
        }
        return "group";
    }
    if (item.text.empty())
        return "empty token";
    return "'" + item.text + "'";
}

const char *groupKindName(Group::Kind kind) {
    switch (kind) {
    case Group::Kind::Paren:
        return "'( ... )'";
    case Group::Kind::Bracket:
        return "'[ ... ]'";
    case Group::Kind::Brace:
        return "'{ ... }'";
    }
    return "group";
}

std::string describeList(const ItemList &items) {
    std::string text = trim(flatten(items));
    if (text.size() > 72)
        text = text.substr(0, 69) + "...";
    return text;
}

// Splits `items` on commas that live at this nesting level.  Groups are single
// items, so a plain scan is a top-level split.
std::vector<ItemList> splitOnCommas(const ItemList &items) {
    std::vector<ItemList> pieces;
    ItemList current;
    for (const Item &item : items) {
        if (item.isText() && item.text == ",") {
            pieces.push_back(current);
            current.clear();
        } else {
            current.push_back(item);
        }
    }
    pieces.push_back(current);
    return pieces;
}

int findTopLevelText(const ItemList &items, const std::string &text,
                     std::size_t start = 0) {
    for (std::size_t index = start; index < items.size(); ++index) {
        if (items[index].isText() && items[index].text == text)
            return static_cast<int>(index);
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Expression AST construction
// ---------------------------------------------------------------------------

ExprPtr makeExpr(ExprKind kind) {
    ExprPtr expr = std::make_shared<Expr>();
    expr->kind = kind;
    return expr;
}

PatternPtr makePattern(PatternKind kind) {
    PatternPtr pattern = std::make_shared<Pattern>();
    pattern->kind = kind;
    return pattern;
}

StmtPtr makeStmt(StmtKind kind) {
    StmtPtr stmt = std::make_shared<Stmt>();
    stmt->kind = kind;
    return stmt;
}

// Binary precedence, lowest binding first (SemanticParser.g expr_* chain).
// `$or`, `$xor`, and `$and` are the pexpression spellings that may survive
// into a pattern constraint; accepting them here keeps pexpression2 and the
// semantic expression language on one parser.
const std::vector<std::vector<std::string>> &binaryPrecedence() {
    static const std::vector<std::vector<std::string>> table = {
        {"||"},
        {"&&", "^^"},
        {"|", "$or"},
        {"^", "$xor"},
        {"&", "$and"},
        {"==", "!=", "f==", "f!="},
        {"<", ">",  "<=",   ">=",   "s<",  "s>",
         "s<=", "s>=", "f<", "f>", "f<=", "f>="},
        {"<<", ">>", "s>>"},
        {"+", "-", "f+", "f-"},
        {"*", "/", "%", "s/", "s%", "f*", "f/"},
    };
    return table;
}

int operatorLevel(const std::string &text) {
    const std::vector<std::vector<std::string>> &table = binaryPrecedence();
    for (std::size_t level = 0; level < table.size(); ++level) {
        for (const std::string &op : table[level]) {
            if (op == text)
                return static_cast<int>(level);
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// Cursor over an Item list
// ---------------------------------------------------------------------------

struct Cursor {
    const ItemList &items;
    std::size_t pos = 0;

    explicit Cursor(const ItemList &list) : items(list) {}

    bool atEnd() const { return pos >= items.size(); }

    const Item *peek(std::size_t ahead = 0) const {
        std::size_t index = pos + ahead;
        return index < items.size() ? &items[index] : nullptr;
    }

    const Item *next() {
        const Item *item = peek();
        if (item)
            ++pos;
        return item;
    }

    bool atText(const char *text, std::size_t ahead = 0) const {
        const Item *item = peek(ahead);
        return item && item->isText() && item->text == text;
    }
};

// ---------------------------------------------------------------------------
// Expression parser
// ---------------------------------------------------------------------------

class ExprParser {
public:
    ExprParser(const ItemList &items, std::string &error)
        : cursor_(items), error_(error) {}

    ExprPtr parseAll() {
        if (cursor_.atEnd()) {
            fail("expected an expression");
            return nullptr;
        }
        ExprPtr expr = parseBinary(0);
        if (!expr)
            return nullptr;
        if (!cursor_.atEnd()) {
            fail("unexpected " + describe(*cursor_.peek()) +
                 " after expression");
            return nullptr;
        }
        return expr;
    }

private:
    void fail(const std::string &message) {
        if (error_.empty())
            error_ = message;
    }

    ExprPtr parseBinary(std::size_t level) {
        if (level >= binaryPrecedence().size())
            return parseUnary();
        ExprPtr lhs = parseBinary(level + 1);
        if (!lhs)
            return nullptr;
        for (;;) {
            const Item *op = cursor_.peek();
            if (!op || !op->isText())
                break;
            if (operatorLevel(op->text) != static_cast<int>(level))
                break;
            std::string text = op->text;
            cursor_.next();
            ExprPtr rhs = parseBinary(level + 1);
            if (!rhs)
                return nullptr;
            ExprPtr node = makeExpr(ExprKind::Binary);
            node->text = text;
            node->args.push_back(lhs);
            node->args.push_back(rhs);
            lhs = node;
        }
        return lhs;
    }

    ExprPtr parseUnary() {
        const Item *token = cursor_.peek();
        if (!token) {
            fail("unexpected end of expression");
            return nullptr;
        }
        if (token->isText()) {
            const std::string &text = token->text;
            if (text == "!" || text == "~" || text == "-" || text == "f-") {
                cursor_.next();
                ExprPtr operand = parseUnary();
                if (!operand)
                    return nullptr;
                ExprPtr node = makeExpr(ExprKind::Unary);
                node->text = text;
                node->args.push_back(operand);
                return node;
            }
            if (text == "*")
                return parseDeref();
            if (text == "&")
                return parseAddressOf();
        }
        return parsePostfix();
    }

    // `*`, `*[space]`, `*:size`, `*[space]:size` followed by the address.
    ExprPtr parseDeref() {
        cursor_.next(); // '*'
        ExprPtr node = makeExpr(ExprKind::Deref);
        const Item *space = cursor_.peek();
        if (space && space->isGroup() && space->group &&
            space->group->kind == Group::Kind::Bracket) {
            node->space = trim(flatten(space->group->items));
            node->hasSpace = true;
            cursor_.next();
        }
        if (cursor_.atText(":")) {
            cursor_.next();
            const Item *sizeItem = cursor_.next();
            long long size = 0;
            if (!sizeItem || !sizeItem->isText() ||
                !parseIntLiteral(sizeItem->text, size)) {
                fail("expected an integer size after ':' in dereference");
                return nullptr;
            }
            node->size = size;
            node->hasSize = true;
        }
        ExprPtr address = parseUnary();
        if (!address)
            return nullptr;
        node->args.push_back(address);
        return node;
    }

    // `&varnode` and `&:size varnode` (SemanticParser.g varnode rules).  The
    // AST has no dedicated address-of kind, so a unary node carries it.
    ExprPtr parseAddressOf() {
        cursor_.next(); // '&'
        ExprPtr node = makeExpr(ExprKind::Unary);
        node->text = "&";
        if (cursor_.atText(":")) {
            cursor_.next();
            const Item *sizeItem = cursor_.next();
            long long size = 0;
            if (!sizeItem || !sizeItem->isText() ||
                !parseIntLiteral(sizeItem->text, size)) {
                fail("expected an integer size after ':' in address-of");
                return nullptr;
            }
            node->size = size;
            node->hasSize = true;
        }
        ExprPtr operand = parsePrimary();
        if (!operand)
            return nullptr;
        node->args.push_back(operand);
        return node;
    }

    ExprPtr parsePostfix() {
        ExprPtr expr = parsePrimary();
        if (!expr)
            return nullptr;
        for (;;) {
            if (cursor_.atText(":")) {
                const Item *sizeItem = cursor_.peek(1);
                long long size = 0;
                if (sizeItem && sizeItem->isText() &&
                    parseIntLiteral(sizeItem->text, size)) {
                    cursor_.next();
                    cursor_.next();
                    ExprPtr node = makeExpr(ExprKind::Sized);
                    node->size = size;
                    node->hasSize = true;
                    node->args.push_back(expr);
                    expr = node;
                    continue;
                }
                break;
            }
            const Item *group = cursor_.peek();
            if (group && group->isGroup() && group->group &&
                group->group->kind == Group::Kind::Bracket) {
                std::vector<ItemList> pieces =
                    splitOnCommas(group->group->items);
                if (pieces.size() != 2)
                    break;
                long long lsb = 0;
                long long nbits = 0;
                bool ok = pieces[0].size() == 1 && pieces[0][0].isText() &&
                          parseIntLiteral(pieces[0][0].text, lsb) &&
                          pieces[1].size() == 1 && pieces[1][0].isText() &&
                          parseIntLiteral(pieces[1][0].text, nbits);
                if (!ok) {
                    fail("expected integer constants in a '[' lsb, nbits ']' "
                         "bit range");
                    return nullptr;
                }
                cursor_.next();
                ExprPtr node = makeExpr(ExprKind::BitRange);
                node->lsb = lsb;
                node->size = nbits;
                node->hasSize = true;
                node->args.push_back(expr);
                expr = node;
                continue;
            }
            break;
        }
        return expr;
    }

    ExprPtr parsePrimary() {
        const Item *token = cursor_.next();
        if (!token) {
            fail("unexpected end of expression");
            return nullptr;
        }
        if (token->isGroup()) {
            const Group *group = token->group.get();
            if (!group) {
                fail("malformed grouped expression");
                return nullptr;
            }
            switch (group->kind) {
            case Group::Kind::Paren: {
                if (group->items.empty()) {
                    fail("empty parenthesised expression");
                    return nullptr;
                }
                ExprParser inner(group->items, error_);
                return inner.parseAll();
            }
            case Group::Kind::Bracket: {
                // `[expr]` used as a computed goto/call/return target.
                if (group->items.empty()) {
                    fail("empty bracketed jump target");
                    return nullptr;
                }
                ExprParser inner(group->items, error_);
                ExprPtr operand = inner.parseAll();
                if (!operand)
                    return nullptr;
                ExprPtr node = makeExpr(ExprKind::Indirect);
                node->args.push_back(operand);
                return node;
            }
            case Group::Kind::Brace:
                fail("unexpected '{ ... }' in expression");
                return nullptr;
            }
        }

        const std::string &text = token->text;
        if (text == "<") {
            const Item *name = cursor_.next();
            if (!name || !name->isText() || !isIdentifierText(name->text)) {
                fail("expected a label name after '<'");
                return nullptr;
            }
            if (!cursor_.atText(">")) {
                fail("expected '>' to close the label reference");
                return nullptr;
            }
            cursor_.next();
            ExprPtr node = makeExpr(ExprKind::Label);
            node->text = name->text;
            return node;
        }

        long long value = 0;
        if (parseIntLiteral(text, value)) {
            ExprPtr node = makeExpr(ExprKind::IntLiteral);
            node->intValue = value;
            return node;
        }

        if (isIdentifierText(text)) {
            const Item *next = cursor_.peek();
            if (next && next->isGroup() && next->group &&
                next->group->kind == Group::Kind::Paren) {
                cursor_.next();
                ExprPtr node = makeExpr(ExprKind::Call);
                node->text = text;
                for (const ItemList &piece :
                     splitOnCommas(next->group->items)) {
                    if (piece.empty())
                        continue; // tolerate `f()` and trailing commas
                    ExprParser argument(piece, error_);
                    ExprPtr parsed = argument.parseAll();
                    if (!parsed)
                        return nullptr;
                    node->args.push_back(parsed);
                }
                return node;
            }
            ExprPtr node = makeExpr(ExprKind::Identifier);
            node->text = text;
            return node;
        }

        fail("unexpected " + describe(*token) + " in expression");
        return nullptr;
    }

    Cursor cursor_;
    std::string &error_;
};

// ---------------------------------------------------------------------------
// Pattern (pequation) parser
// ---------------------------------------------------------------------------

bool isConstraintOperator(const std::string &text) {
    return text == "=" || text == "==" || text == "!=" || text == "<" ||
           text == "<=" || text == ">" || text == ">=";
}

std::string normalizeConstraintOperator(const std::string &text) {
    // Ghidra spells the equality constraint with the ASSIGN token.
    return text == "==" ? std::string("=") : text;
}

bool isPatternBoundary(const std::string &text) {
    // `$and`/`$or`/`$xor` are pexpression2 operators, not pattern operators,
    // so they stay inside a constraint's right-hand side.
    return text == "&" || text == "|" || text == ";" || text == "..." ||
           text == "&&" || text == "||" || text == "^^";
}

class PatternParser {
public:
    PatternParser(const ItemList &items, std::string &error)
        : cursor_(items), error_(error) {}

    PatternPtr parseAll() {
        if (cursor_.atEnd()) {
            fail("empty bit pattern");
            return nullptr;
        }
        PatternPtr pattern = parseOr();
        if (!pattern)
            return nullptr;
        if (!cursor_.atEnd()) {
            fail("unexpected " + describe(*cursor_.peek()) +
                 " after bit pattern");
            return nullptr;
        }
        return pattern;
    }

private:
    void fail(const std::string &message) {
        if (error_.empty())
            error_ = message;
    }

    // `...` is lexed as one token; tolerate a lexer that produced three dots.
    bool atEllipsis() const {
        const Item *first = cursor_.peek();
        if (!first || !first->isText())
            return false;
        if (first->text == "...")
            return true;
        const Item *second = cursor_.peek(1);
        const Item *third = cursor_.peek(2);
        return first->text == "." && second && second->isText() &&
               second->text == "." && third && third->isText() &&
               third->text == ".";
    }

    std::size_t ellipsisLength() const {
        const Item *first = cursor_.peek();
        return (first && first->text == "...") ? 1 : 3;
    }

    void consumeEllipsis() {
        std::size_t length = ellipsisLength();
        for (std::size_t index = 0; index < length; ++index)
            cursor_.next();
    }

    bool atomFollowsEllipsis() const {
        const Item *after = cursor_.peek(ellipsisLength());
        if (!after)
            return false;
        if (after->isGroup())
            return after->group && after->group->kind == Group::Kind::Paren;
        if (!after->isText())
            return false;
        return after->text == "..." || isIdentifierText(after->text);
    }

    PatternPtr parseOr() {
        PatternPtr first = parseSequence();
        if (!first)
            return nullptr;
        std::vector<PatternPtr> parts;
        parts.push_back(first);
        while (cursor_.atText("|")) {
            cursor_.next();
            PatternPtr next = parseSequence();
            if (!next)
                return nullptr;
            parts.push_back(next);
        }
        if (parts.size() == 1)
            return parts[0];
        PatternPtr node = makePattern(PatternKind::Or);
        node->parts = parts;
        return node;
    }

    PatternPtr parseSequence() {
        PatternPtr first = parseAnd();
        if (!first)
            return nullptr;
        std::vector<PatternPtr> parts;
        parts.push_back(first);
        while (cursor_.atText(";")) {
            cursor_.next();
            PatternPtr next = parseAnd();
            if (!next)
                return nullptr;
            parts.push_back(next);
        }
        if (parts.size() == 1)
            return parts[0];
        PatternPtr node = makePattern(PatternKind::Sequence);
        node->parts = parts;
        return node;
    }

    PatternPtr parseAnd() {
        PatternPtr first = parseEllipsis();
        if (!first)
            return nullptr;
        std::vector<PatternPtr> parts;
        parts.push_back(first);
        while (cursor_.atText("&")) {
            cursor_.next();
            PatternPtr next = parseEllipsis();
            if (!next)
                return nullptr;
            parts.push_back(next);
        }
        if (parts.size() == 1)
            return parts[0];
        PatternPtr node = makePattern(PatternKind::And);
        node->parts = parts;
        return node;
    }

    // `...`, `...atom`, `atom...`, `...atom...` (SleighParser.g
    // pequation_ellipsis).  A `...` that is not followed by an atom is the
    // match-anything pattern.
    PatternPtr parseEllipsis() {
        bool left = false;
        if (atEllipsis()) {
            bool follows = atomFollowsEllipsis();
            consumeEllipsis();
            if (!follows)
                return makePattern(PatternKind::Empty);
            left = true;
        }
        PatternPtr atom = parseAtom();
        if (!atom)
            return nullptr;
        bool right = false;
        if (atEllipsis()) {
            consumeEllipsis();
            right = true;
        }
        if (!left && !right)
            return atom;
        PatternPtr node = makePattern(PatternKind::Ellipsis);
        node->ellipsisLeft = left;
        node->ellipsisRight = right;
        node->parts.push_back(atom);
        return node;
    }

    PatternPtr parseAtom() {
        const Item *token = cursor_.peek();
        if (!token) {
            fail("expected a bit pattern element");
            return nullptr;
        }
        if (token->isGroup()) {
            if (!token->group ||
                token->group->kind != Group::Kind::Paren) {
                fail("unexpected " + describe(*token) + " in bit pattern");
                return nullptr;
            }
            cursor_.next();
            PatternParser inner(token->group->items, error_);
            return inner.parseAll();
        }

        cursor_.next();
        if (token->text == "...")
            return makePattern(PatternKind::Empty);
        if (!isIdentifierText(token->text)) {
            fail("unexpected " + describe(*token) + " in bit pattern");
            return nullptr;
        }

        const Item *op = cursor_.peek();
        if (op && op->isText() && isConstraintOperator(op->text)) {
            std::string opText = op->text;
            cursor_.next();
            // A constraint's right side is a pexpression2; it ends at the
            // next pattern operator (`&`, `|`, `;`, `...`).
            ItemList operands;
            while (!cursor_.atEnd()) {
                const Item *candidate = cursor_.peek();
                if (candidate->isText() &&
                    isPatternBoundary(candidate->text))
                    break;
                operands.push_back(*candidate);
                cursor_.next();
            }
            if (operands.empty()) {
                fail("expected an expression after '" + opText +
                     "' in constraint on '" + token->text + "'");
                return nullptr;
            }
            ExprPtr value;
            if (!parseExpression(operands, value, error_))
                return nullptr;
            PatternPtr node = makePattern(PatternKind::Constraint);
            node->name = token->text;
            node->op = normalizeConstraintOperator(opText);
            node->value = value;
            return node;
        }

        PatternPtr node = makePattern(PatternKind::Operand);
        node->name = token->text;
        return node;
    }

    Cursor cursor_;
    std::string &error_;
};

// ---------------------------------------------------------------------------
// Statement parsing
// ---------------------------------------------------------------------------

// Store assignment target: `sizedstar expr` (SemanticParser.g lvalue).  In
// lvalue position the dereference applies to a *full* expression, so
// `*[ram]:8 base+8 = v` stores at `base+8` rather than at `base`.
bool parseStoreTarget(const ItemList &items, ExprPtr &out,
                      std::string &error) {
    std::size_t index = 1; // items[0] is '*'
    ExprPtr node = makeExpr(ExprKind::Deref);
    if (index < items.size() && items[index].isGroup() && items[index].group &&
        items[index].group->kind == Group::Kind::Bracket) {
        node->space = trim(flatten(items[index].group->items));
        node->hasSpace = true;
        ++index;
    }
    if (index < items.size() && items[index].isText() &&
        items[index].text == ":") {
        ++index;
        if (index >= items.size() || !items[index].isText() ||
            !parseIntLiteral(items[index].text, node->size)) {
            error = "expected an integer size after ':' in store target";
            return false;
        }
        node->hasSize = true;
        ++index;
    }
    if (index >= items.size()) {
        error = "missing address expression in store target";
        return false;
    }
    ItemList addressItems(items.begin() + index, items.end());
    ExprPtr address;
    if (!parseExpression(addressItems, address, error))
        return false;
    node->args.push_back(address);
    out = node;
    return true;
}

bool parseAssignmentTarget(const ItemList &items, ExprPtr &out,
                           std::string &error) {
    if (items.empty()) {
        error = "missing assignment target";
        return false;
    }
    if (items[0].isText() && items[0].text == "*")
        return parseStoreTarget(items, out, error);
    ExprPtr target;
    if (!parseExpression(items, target, error))
        return false;
    switch (target->kind) {
    case ExprKind::Identifier:
    case ExprKind::Sized:
    case ExprKind::BitRange:
    case ExprKind::Deref:
        break;
    default:
        error = "invalid assignment target";
        return false;
    }
    out = target;
    return true;
}

// Jump destinations: identifier, `<label>`, `[expr]`, integer, and the
// Ghidra relative form `constant [identifier]`.
bool parseJumpTarget(const ItemList &items, ExprPtr &out, std::string &error) {
    if (items.empty()) {
        error = "missing jump target";
        return false;
    }
    if (items.size() == 2 && items[0].isText() && items[1].isGroup() &&
        items[1].group && items[1].group->kind == Group::Kind::Bracket) {
        long long constant = 0;
        const ItemList &inner = items[1].group->items;
        if (parseIntLiteral(items[0].text, constant) && inner.size() == 1 &&
            inner[0].isText() && isIdentifierText(inner[0].text)) {
            ExprPtr base = makeExpr(ExprKind::IntLiteral);
            base->intValue = constant;
            ExprPtr index = makeExpr(ExprKind::Identifier);
            index->text = inner[0].text;
            ExprPtr sum = makeExpr(ExprKind::Binary);
            sum->text = "+";
            sum->args.push_back(base);
            sum->args.push_back(index);
            ExprPtr node = makeExpr(ExprKind::Indirect);
            node->args.push_back(sum);
            out = node;
            return true;
        }
    }
    return parseExpression(items, out, error);
}

bool parseLocalStatement(const ItemList &items, std::vector<StmtPtr> &out,
                         std::string &error) {
    if (items.size() < 2 || !items[1].isText() ||
        !isIdentifierText(items[1].text)) {
        error = "'local' requires an identifier name";
        return false;
    }
    const std::string name = items[1].text;
    long long size = -1;
    std::size_t index = 2;
    if (index < items.size() && items[index].isText() &&
        items[index].text == ":") {
        ++index;
        if (index >= items.size() || !items[index].isText() ||
            !parseIntLiteral(items[index].text, size)) {
            error = "expected an integer size after ':' in local declaration";
            return false;
        }
        ++index;
    }

    StmtPtr declaration = makeStmt(StmtKind::LocalDecl);
    declaration->name = name;
    declaration->size = size;

    if (index >= items.size()) {
        out.push_back(declaration);
        return true;
    }
    if (!(items[index].isText() && items[index].text == "=")) {
        error = "unexpected " + describe(items[index]) +
                " in local declaration";
        return false;
    }

    ItemList targetItems(items.begin() + 1, items.begin() + index);
    ItemList valueItems(items.begin() + index + 1, items.end());
    if (valueItems.empty()) {
        error = "missing value after '=' in local declaration";
        return false;
    }
    ExprPtr target;
    if (!parseAssignmentTarget(targetItems, target, error))
        return false;
    ExprPtr value;
    if (!parseExpression(valueItems, value, error))
        return false;

    StmtPtr assignment = makeStmt(StmtKind::Assign);
    assignment->name = name;
    assignment->size = size;
    assignment->target = target;
    assignment->value = value;

    out.push_back(declaration);
    out.push_back(assignment);
    return true;
}

bool parseIfStatement(const ItemList &items, std::vector<StmtPtr> &out,
                      std::string &error) {
    int gotoIndex = findTopLevelText(items, "goto", 1);
    if (gotoIndex < 0) {
        error = "'if' statement must be followed by 'goto'";
        return false;
    }
    if (gotoIndex == 1) {
        error = "missing condition after 'if'";
        return false;
    }
    ItemList conditionItems(items.begin() + 1, items.begin() + gotoIndex);
    ItemList targetItems(items.begin() + gotoIndex + 1, items.end());
    if (targetItems.empty()) {
        error = "missing jump target after 'goto'";
        return false;
    }

    ExprPtr condition;
    if (!parseExpression(conditionItems, condition, error))
        return false;
    ExprPtr target;
    if (!parseJumpTarget(targetItems, target, error))
        return false;

    StmtPtr statement = makeStmt(StmtKind::If);
    statement->value = condition;
    statement->target = target;
    out.push_back(statement);
    return true;
}

bool parseCrossBuild(const ItemList &items, std::vector<StmtPtr> &out,
                     std::string &error) {
    ItemList operands(items.begin() + 1, items.end());
    if (operands.empty()) {
        error = "'crossbuild' requires a table name";
        return false;
    }

    StmtPtr statement = makeStmt(StmtKind::CrossBuild);
    int comma = findTopLevelText(operands, ",");
    if (comma >= 0) {
        ItemList varnodeItems(operands.begin(), operands.begin() + comma);
        ItemList tableItems(operands.begin() + comma + 1, operands.end());
        if (varnodeItems.empty()) {
            error = "missing varnode before ',' in 'crossbuild'";
            return false;
        }
        if (tableItems.size() != 1 || !tableItems[0].isText() ||
            !isIdentifierText(tableItems[0].text)) {
            error = "expected a table name after ',' in 'crossbuild'";
            return false;
        }
        ExprPtr varnode;
        if (!parseExpression(varnodeItems, varnode, error))
            return false;
        statement->value = varnode;
        statement->name = tableItems[0].text;
    } else if (operands.size() == 1 && operands[0].isText() &&
               isIdentifierText(operands[0].text)) {
        // `crossbuild table;`
        statement->name = operands[0].text;
    } else {
        // `crossbuild varnode table;` -- the table is the final identifier.
        const Item &table = operands.back();
        if (!table.isText() || !isIdentifierText(table.text)) {
            error = "expected a table name at the end of 'crossbuild'";
            return false;
        }
        ItemList varnodeItems(operands.begin(), operands.end() - 1);
        ExprPtr varnode;
        if (!parseExpression(varnodeItems, varnode, error))
            return false;
        statement->value = varnode;
        statement->name = table.text;
    }
    out.push_back(statement);
    return true;
}

bool parseStatement(const ItemList &items, std::vector<StmtPtr> &out,
                    std::string &error) {
    if (items.empty())
        return true;

    const bool headIsText = items[0].isText();
    const std::string head = headIsText ? items[0].text : std::string();

    if (headIsText && head == "local")
        return parseLocalStatement(items, out, error);

    if (headIsText && head == "if")
        return parseIfStatement(items, out, error);

    if (headIsText && (head == "goto" || head == "call")) {
        ItemList targetItems(items.begin() + 1, items.end());
        ExprPtr target;
        if (!parseJumpTarget(targetItems, target, error))
            return false;
        StmtPtr statement =
            makeStmt(head == "goto" ? StmtKind::Goto : StmtKind::Call);
        statement->target = target;
        if (target->kind == ExprKind::Identifier)
            statement->name = target->text;
        out.push_back(statement);
        return true;
    }

    if (headIsText && head == "return") {
        StmtPtr statement = makeStmt(StmtKind::Return);
        if (items.size() > 1) {
            ItemList valueItems(items.begin() + 1, items.end());
            ExprPtr value;
            if (!parseExpression(valueItems, value, error))
                return false;
            // `return [expr]` documents the computed-address form.
            statement->value = value;
        }
        out.push_back(statement);
        return true;
    }

    if (headIsText && head == "build") {
        if (items.size() != 2 || !items[1].isText() ||
            !isIdentifierText(items[1].text)) {
            error = "'build' requires a single table name";
            return false;
        }
        StmtPtr statement = makeStmt(StmtKind::Build);
        statement->name = items[1].text;
        out.push_back(statement);
        return true;
    }

    if (headIsText && head == "crossbuild")
        return parseCrossBuild(items, out, error);

    if (headIsText && head == "export") {
        if (items.size() < 2) {
            error = "'export' requires an operand";
            return false;
        }
        ItemList valueItems(items.begin() + 1, items.end());
        ExprPtr value;
        if (!parseExpression(valueItems, value, error))
            return false;
        StmtPtr statement = makeStmt(StmtKind::Export);
        statement->value = value;
        if (value->kind == ExprKind::Identifier) {
            statement->name = value->text;
        } else if (value->kind == ExprKind::Deref && !value->args.empty() &&
                   value->args[0]->kind == ExprKind::Identifier) {
            // `export *[space]:size tmp` exports the varnode named `tmp`.
            statement->name = value->args[0]->text;
        }
        out.push_back(statement);
        return true;
    }

    // `name:` label (Ghidra's older colon form).
    if (items.size() == 2 && items[0].isText() &&
        isIdentifierText(items[0].text) && items[1].isText() &&
        items[1].text == ":") {
        StmtPtr statement = makeStmt(StmtKind::Label);
        statement->name = items[0].text;
        out.push_back(statement);
        return true;
    }

    int equals = findTopLevelText(items, "=");
    if (equals >= 0) {
        ItemList targetItems(
            items.begin(), items.begin() + static_cast<std::ptrdiff_t>(equals));
        ItemList valueItems(
            items.begin() + static_cast<std::ptrdiff_t>(equals) + 1,
            items.end());
        if (valueItems.empty()) {
            error = "missing value after '='";
            return false;
        }
        ExprPtr target;
        if (!parseAssignmentTarget(targetItems, target, error))
            return false;
        ExprPtr value;
        if (!parseExpression(valueItems, value, error))
            return false;
        StmtPtr statement = makeStmt(StmtKind::Assign);
        statement->target = target;
        statement->value = value;
        if (target->kind == ExprKind::Identifier)
            statement->name = target->text;
        out.push_back(statement);
        return true;
    }

    // Bare expression statement: a function call, macro invocation, etc.
    ExprPtr expression;
    if (!parseExpression(items, expression, error))
        return false;
    StmtPtr statement = makeStmt(StmtKind::ExprStmt);
    statement->value = expression;
    out.push_back(statement);
    return true;
}

// Labels and section labels are self-terminating, so one semicolon-delimited
// chunk may begin with several of them.
bool parseChunk(const ItemList &chunk, std::vector<StmtPtr> &out,
                std::string &error) {
    std::size_t index = 0;
    while (index < chunk.size()) {
        const Item &item = chunk[index];
        if (item.isText() &&
            (item.text == "<<" ||
             (item.text == "<" && index + 1 < chunk.size() &&
              chunk[index + 1].isText() && chunk[index + 1].text == "<"))) {
            // Ghidra's real section marker is `<<name>>` (SleighEcho.g prints
            // exactly that); the older documented form is `[name]`.
            std::size_t nameIndex =
                item.text == "<<" ? index + 1 : index + 2;
            std::size_t closeIndex = nameIndex + 1;
            bool closed =
                closeIndex < chunk.size() && chunk[closeIndex].isText() &&
                (chunk[closeIndex].text == ">>" ||
                 (chunk[closeIndex].text == ">" &&
                  closeIndex + 1 < chunk.size() &&
                  chunk[closeIndex + 1].isText() &&
                  chunk[closeIndex + 1].text == ">"));
            if (closed && chunk[nameIndex].isText() &&
                isIdentifierText(chunk[nameIndex].text)) {
                StmtPtr statement = makeStmt(StmtKind::Label);
                statement->name = chunk[nameIndex].text;
                out.push_back(statement);
                index = closeIndex + 1;
                if (chunk[closeIndex].text == ">")
                    ++index;
                continue;
            }
        }
        if (item.isText() && item.text == "<") {
            if (index + 2 < chunk.size() && chunk[index + 1].isText() &&
                isIdentifierText(chunk[index + 1].text) &&
                chunk[index + 2].isText() && chunk[index + 2].text == ">") {
                StmtPtr statement = makeStmt(StmtKind::Label);
                statement->name = chunk[index + 1].text;
                out.push_back(statement);
                index += 3;
                continue;
            }
            break;
        }
        if (item.isText() && isIdentifierText(item.text) &&
            index + 1 < chunk.size() && chunk[index + 1].isText() &&
            chunk[index + 1].text == ":") {
            // `name:` is a label unless the colon introduces an integer size
            // (`name:4 = ...`), which is a sized lvalue.
            long long unused = 0;
            bool sized = index + 2 < chunk.size() &&
                         chunk[index + 2].isText() &&
                         parseIntLiteral(chunk[index + 2].text, unused);
            if (!sized) {
                StmtPtr statement = makeStmt(StmtKind::Label);
                statement->name = item.text;
                out.push_back(statement);
                index += 2;
                continue;
            }
        }
        if (item.isGroup() && item.group &&
            item.group->kind == Group::Kind::Bracket) {
            StmtPtr statement = makeStmt(StmtKind::Label);
            statement->name = trim(flatten(item.group->items));
            out.push_back(statement);
            ++index;
            continue;
        }
        break;
    }
    if (index >= chunk.size())
        return true;

    ItemList rest(chunk.begin() + static_cast<std::ptrdiff_t>(index),
                  chunk.end());
    std::string detail;
    if (!parseStatement(rest, out, detail)) {
        if (detail.empty())
            detail = "unrecognised statement";
        error = "malformed statement `" + describeList(rest) + "`: " + detail;
        return false;
    }
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// Public entry points
// ---------------------------------------------------------------------------

bool parsePattern(const std::vector<Item> &items, PatternPtr &out,
                  std::string &error) {
    out.reset();
    error.clear();
    PatternParser parser(items, error);
    PatternPtr pattern = parser.parseAll();
    if (!pattern) {
        if (error.empty())
            error = "invalid bit pattern";
        return false;
    }
    out = pattern;
    return true;
}

bool parseExpression(const std::vector<Item> &items, ExprPtr &out,
                     std::string &error) {
    out.reset();
    error.clear();
    if (items.empty()) {
        error = "empty expression";
        return false;
    }
    ExprParser parser(items, error);
    ExprPtr expression = parser.parseAll();
    if (!expression) {
        if (error.empty())
            error = "invalid expression";
        return false;
    }
    out = expression;
    return true;
}

bool parsePcodeItems(const std::vector<Item> &items, std::vector<StmtPtr> &out,
                     std::string &error) {
    out.clear();
    error.clear();

    ItemList chunk;
    for (const Item &item : items) {
        if (item.isText() && item.text == ";") {
            if (!chunk.empty()) {
                if (!parseChunk(chunk, out, error)) {
                    chunk.clear();
                    return false;
                }
                chunk.clear();
            }
            continue;
        }
        chunk.push_back(item);
    }
    if (!chunk.empty() && !parseChunk(chunk, out, error))
        return false;
    return true;
}

bool parsePcodeBlock(const std::shared_ptr<Group> &brace,
                     std::vector<StmtPtr> &out, std::string &error) {
    out.clear();
    error.clear();
    if (!brace) {
        error = "missing '{ ... }' semantic body";
        return false;
    }
    if (brace->kind != Group::Kind::Brace) {
        error = std::string("semantic body must be a '{ ... }' block, not a ") +
                groupKindName(brace->kind) + " block";
        return false;
    }
    return parsePcodeItems(brace->items, out, error);
}

} // namespace sleigh
