// Typed parser for SLEIGH `define` declarations and `attach` directives.
//
// Each function returns false when the unit is not of the expected shape.  An
// empty `error` means "not mine"; a non-empty `error` means the unit was
// recognized but malformed.
#include "SleighInternal.hpp"

#include <cctype>
#include <map>
#include <string>
#include <vector>

namespace sleigh {
namespace {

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

std::string trimCopy(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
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

std::string lowerCopy(std::string text) {
    for (char &c : text) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return text;
}

std::string unquote(const std::string &text) {
    std::string trimmed = trimCopy(text);
    if (trimmed.size() >= 2) {
        char front = trimmed.front();
        char back = trimmed.back();
        if ((front == '"' && back == '"') ||
            (front == '\'' && back == '\'')) {
            return trimmed.substr(1, trimmed.size() - 2);
        }
    }
    return trimmed;
}

bool isQuoted(const std::string &text) {
    std::string trimmed = trimCopy(text);
    return trimmed.size() >= 2 && trimmed.front() == '"' &&
           trimmed.back() == '"';
}

bool parseIntegerLiteral(const std::string &text, long long &value) {
    std::string body = unquote(text);
    if (body.empty()) {
        return false;
    }

    bool negative = false;
    size_t i = 0;
    if (body[0] == '+' || body[0] == '-') {
        negative = body[0] == '-';
        i = 1;
    }
    if (i >= body.size()) {
        return false;
    }

    int base = 10;
    if (body[i] == '0' && i + 1 < body.size() &&
        (body[i + 1] == 'x' || body[i + 1] == 'X')) {
        base = 16;
        i += 2;
    } else if (body[i] == '0' && i + 1 < body.size() &&
               (body[i + 1] == 'b' || body[i + 1] == 'B')) {
        base = 2;
        i += 2;
    }

    const size_t digitsBegin = i;
    unsigned long long result = 0;
    for (; i < body.size(); ++i) {
        char c = body[i];
        int digit = -1;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (base == 16 && c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (base == 16 && c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return false;
        }
        if (digit < 0 || digit >= base) {
            return false;
        }
        result = result * static_cast<unsigned long long>(base) +
                 static_cast<unsigned long long>(digit);
    }
    if (i == digitsBegin) {
        return false;
    }

    value = negative ? -static_cast<long long>(result)
                     : static_cast<long long>(result);
    return true;
}

bool isIntegerWord(const std::string &text) {
    long long ignored = 0;
    return parseIntegerLiteral(text, ignored);
}

bool isFieldModifier(const std::string &text) {
    std::string lowered = lowerCopy(trimCopy(text));
    return lowered == "signed" || lowered == "hex" || lowered == "dec" ||
           lowered == "noflow";
}

void collectKeyValueTail(const std::vector<Item> &items, size_t start,
                         std::map<std::string, std::string> &attributes,
                         std::vector<std::string> &flags) {
    size_t i = start;
    while (i < items.size()) {
        if (!items[i].isText()) {
            ++i;
            continue;
        }
        if (i + 2 < items.size() && items[i + 1].isText() &&
            items[i + 1].text == "=" && items[i + 2].isText()) {
            attributes[lowerCopy(items[i].text)] = unquote(items[i + 2].text);
            i += 3;
            continue;
        }
        flags.push_back(items[i].text);
        ++i;
    }
}

bool parseFieldList(const std::vector<Item> &items, size_t start,
                    std::vector<FieldDef> &fields,
                    std::map<std::string, std::string> &attributes,
                    std::vector<std::string> &flags, const Location &location,
                    std::string &error) {
    size_t i = start;
    while (i < items.size()) {
        if (!items[i].isText()) {
            ++i;
            continue;
        }
        const std::string name = items[i].text;

        if (i + 2 < items.size() && items[i + 1].isText() &&
            items[i + 1].text == "=" && items[i + 2].isGroup() &&
            items[i + 2].group &&
            items[i + 2].group->kind == Group::Kind::Paren) {
            std::vector<std::string> bounds = groupWords(items[i + 2].group);
            long long low = 0;
            long long high = 0;
            if (bounds.size() != 2 || !parseIntegerLiteral(bounds[0], low) ||
                !parseIntegerLiteral(bounds[1], high)) {
                error = "malformed field '" + name + "' at " +
                        describeLocation(location);
                return false;
            }
            FieldDef field;
            field.name = name;
            field.low = low;
            field.high = high;
            field.location = location;
            i += 3;
            while (i < items.size() && items[i].isText() &&
                   isFieldModifier(items[i].text)) {
                field.attributes.push_back(lowerCopy(items[i].text));
                ++i;
            }
            fields.push_back(std::move(field));
            continue;
        }

        if (i + 2 < items.size() && items[i + 1].isText() &&
            items[i + 1].text == "=" && items[i + 2].isText()) {
            attributes[lowerCopy(name)] = unquote(items[i + 2].text);
            i += 3;
            continue;
        }

        flags.push_back(name);
        ++i;
    }
    return true;
}

bool hasFlag(const std::vector<std::string> &flags, const std::string &flag) {
    const std::string wanted = lowerCopy(flag);
    for (const std::string &entry : flags) {
        if (lowerCopy(entry) == wanted) {
            return true;
        }
    }
    return false;
}

bool parseEndian(Endian &out, const std::string &text,
                 const Location &location, std::string &error) {
    std::string value = lowerCopy(unquote(text));
    if (value == "big") {
        out = Endian::Big;
        return true;
    }
    if (value == "little") {
        out = Endian::Little;
        return true;
    }
    error = "unknown endian '" + text + "' at " + describeLocation(location);
    return false;
}

bool parseEndianDeclaration(const Unit &unit, Spec &spec, std::string &error) {
    const std::vector<Item> &items = unit.items;
    if (items.size() < 4 || !items[2].isText() || items[2].text != "=" ||
        !items[3].isText()) {
        error = "malformed endian declaration at " +
                describeLocation(unit.location);
        return false;
    }
    return parseEndian(spec.endian, items[3].text, unit.location, error);
}

bool parseAlignmentDeclaration(const Unit &unit, Spec &spec,
                               std::string &error) {
    const std::vector<Item> &items = unit.items;
    if (items.size() < 4 || !items[2].isText() || items[2].text != "=" ||
        !items[3].isText()) {
        error = "malformed alignment declaration at " +
                describeLocation(unit.location);
        return false;
    }
    long long alignment = 0;
    if (!parseIntegerLiteral(items[3].text, alignment)) {
        error = "expected an integer alignment at " +
                describeLocation(unit.location);
        return false;
    }
    spec.alignment = alignment;
    return true;
}

bool parseSpaceDeclaration(const Unit &unit, Spec &spec, std::string &error) {
    const std::vector<Item> &items = unit.items;
    if (items.size() < 3 || !items[2].isText()) {
        error = "malformed space declaration at " +
                describeLocation(unit.location);
        return false;
    }

    SpaceDef space;
    space.name = items[2].text;
    space.location = unit.location;
    collectKeyValueTail(items, 3, space.attributes, space.flags);

    auto type = space.attributes.find("type");
    if (type != space.attributes.end()) {
        space.type = type->second;
    }
    auto size = space.attributes.find("size");
    if (size != space.attributes.end()) {
        parseIntegerLiteral(size->second, space.size);
    }
    auto wordsize = space.attributes.find("wordsize");
    if (wordsize != space.attributes.end()) {
        parseIntegerLiteral(wordsize->second, space.wordsize);
    }
    space.isDefault = hasFlag(space.flags, "default");

    spec.spaces.push_back(std::move(space));
    return true;
}

bool parseTokenDeclaration(const Unit &unit, Spec &spec, std::string &error) {
    const std::vector<Item> &items = unit.items;
    if (items.size() < 4 || !items[2].isText() || !items[3].isGroup() ||
        !items[3].group || items[3].group->kind != Group::Kind::Paren) {
        error = "malformed token declaration at " +
                describeLocation(unit.location);
        return false;
    }

    TokenDef token;
    token.name = items[2].text;
    token.location = unit.location;

    std::vector<std::string> width = groupWords(items[3].group);
    if (width.empty() || !parseIntegerLiteral(width[0], token.size)) {
        error = "expected a token bit width at " +
                describeLocation(unit.location);
        return false;
    }

    size_t i = 4;
    if (i + 2 < items.size() && items[i].isText() &&
        lowerCopy(items[i].text) == "endian" && items[i + 1].isText() &&
        items[i + 1].text == "=" && items[i + 2].isText()) {
        if (!parseEndian(token.endian, items[i + 2].text, unit.location,
                         error)) {
            return false;
        }
        token.hasExplicitEndian = true;
        i += 3;
    }

    if (!parseFieldList(items, i, token.fields, token.attributes,
                        token.flags, unit.location, error)) {
        return false;
    }

    spec.tokens.push_back(std::move(token));
    return true;
}

bool parseContextDeclaration(const Unit &unit, Spec &spec,
                             std::string &error) {
    const std::vector<Item> &items = unit.items;
    if (items.size() < 3 || !items[2].isText()) {
        error = "malformed context declaration at " +
                describeLocation(unit.location);
        return false;
    }

    ContextDef context;
    context.name = items[2].text;
    context.location = unit.location;
    if (!parseFieldList(items, 3, context.fields, context.attributes,
                        context.flags, unit.location, error)) {
        return false;
    }

    spec.contexts.push_back(std::move(context));
    return true;
}

bool parseVarnodeDeclaration(const Unit &unit, Spec &spec,
                             const std::string &spaceName,
                             std::string &error) {
    const std::vector<Item> &items = unit.items;

    VarnodeDef varnode;
    varnode.space = spaceName;
    varnode.location = unit.location;

    std::vector<bool> consumed(items.size(), false);
    bool haveOffset = false;
    bool haveSize = false;
    size_t i = 2;
    while (i + 2 < items.size()) {
        if (!items[i].isText() || !items[i + 1].isText() ||
            !items[i + 2].isText() || items[i + 1].text != "=") {
            ++i;
            continue;
        }
        std::string key = lowerCopy(items[i].text);
        if (key != "offset" && key != "size") {
            ++i;
            continue;
        }
        long long value = 0;
        if (!parseIntegerLiteral(items[i + 2].text, value)) {
            error = "expected an integer for '" + items[i].text + "' at " +
                    describeLocation(unit.location);
            return false;
        }
        if (key == "offset") {
            varnode.offset = value;
            haveOffset = true;
        } else {
            varnode.size = value;
            haveSize = true;
        }
        consumed[i] = consumed[i + 1] = consumed[i + 2] = true;
        i += 3;
    }

    if (!haveOffset || !haveSize) {
        error = "varnode declaration requires 'offset' and 'size' at " +
                describeLocation(unit.location);
        return false;
    }

    std::shared_ptr<Group> names = firstGroup(items, Group::Kind::Bracket);
    if (names) {
        for (const std::string &word : groupWords(names)) {
            varnode.names.push_back(unquote(word));
        }
    } else {
        for (size_t index = 2; index < items.size(); ++index) {
            if (!items[index].isText() || consumed[index]) {
                continue;
            }
            std::string word = unquote(items[index].text);
            if (word.empty() || word == "=" || word == ",") {
                continue;
            }
            varnode.names.push_back(word);
        }
    }

    if (varnode.names.empty()) {
        // A nameless declaration is meaningless, but Ghidra's own bank keeps
        // such entries as anonymous holes.  Preserve the space name.
        varnode.names.push_back(spaceName);
    }

    spec.varnodes.push_back(std::move(varnode));
    return true;
}

bool parseBitrangeDeclaration(const Unit &unit, Spec &spec,
                              std::string &error) {
    const std::vector<Item> &items = unit.items;
    size_t i = 2;
    bool any = false;

    while (i < items.size()) {
        if (!items[i].isText()) {
            ++i;
            continue;
        }
        if (i + 3 >= items.size() || !items[i + 1].isText() ||
            items[i + 1].text != "=" || !items[i + 2].isText() ||
            !items[i + 3].isGroup() || !items[i + 3].group ||
            items[i + 3].group->kind != Group::Kind::Bracket) {
            error = "malformed bitrange declaration at " +
                    describeLocation(unit.location);
            return false;
        }

        std::vector<std::string> bounds = groupWords(items[i + 3].group);
        long long lsb = 0;
        long long nbits = 0;
        if (bounds.size() != 2 || !parseIntegerLiteral(bounds[0], lsb) ||
            !parseIntegerLiteral(bounds[1], nbits)) {
            error = "malformed bitrange bounds at " +
                    describeLocation(unit.location);
            return false;
        }

        BitRangeDef range;
        range.name = items[i].text;
        range.base = items[i + 2].text;
        range.lsb = lsb;
        range.nbits = nbits;
        range.location = unit.location;
        spec.bitRanges.push_back(std::move(range));
        any = true;
        i += 4;
    }

    if (!any) {
        error = "expected a bitrange definition at " +
                describeLocation(unit.location);
        return false;
    }
    return true;
}

bool parsePcodeopDeclaration(const Unit &unit, Spec &spec,
                             std::string &error) {
    PcodeOpDef op;
    op.location = unit.location;
    for (size_t i = 2; i < unit.items.size(); ++i) {
        if (!unit.items[i].isText()) {
            continue;
        }
        std::string word = unquote(unit.items[i].text);
        if (word.empty() || word == ",") {
            continue;
        }
        op.names.push_back(word);
    }
    if (op.names.empty()) {
        error = "expected at least one pcodeop name at " +
                describeLocation(unit.location);
        return false;
    }
    spec.pcodeops.push_back(std::move(op));
    return true;
}

bool looksLikeVarnode(const std::vector<Item> &items) {
    bool haveOffset = false;
    bool haveSize = false;
    for (size_t i = 2; i + 2 < items.size(); ++i) {
        if (!items[i].isText() || !items[i + 1].isText() ||
            !items[i + 2].isText() || items[i + 1].text != "=") {
            continue;
        }
        std::string key = lowerCopy(items[i].text);
        if (key == "offset") {
            haveOffset = true;
        } else if (key == "size") {
            haveSize = true;
        }
    }
    return haveOffset && haveSize;
}

// Collect the integer/identifier entries of an attachment list.  A leading
// `-` token is folded into the following number.
void collectAttachmentList(const std::shared_ptr<Group> &group,
                           std::vector<std::string> &values,
                           std::vector<bool> *stringFlags,
                           bool stripQuotesInValues) {
    std::vector<std::string> words = groupWords(group);
    for (size_t i = 0; i < words.size(); ++i) {
        std::string word = words[i];
        if (word == "-" && i + 1 < words.size() &&
            isIntegerWord(words[i + 1])) {
            values.push_back("-" + unquote(words[i + 1]));
            if (stringFlags) {
                stringFlags->push_back(false);
            }
            ++i;
            continue;
        }
        if (isQuoted(word)) {
            values.push_back(stripQuotesInValues ? unquote(word) : word);
            if (stringFlags) {
                stringFlags->push_back(true);
            }
            continue;
        }
        values.push_back(unquote(word));
        if (stringFlags) {
            stringFlags->push_back(false);
        }
    }
}

} // namespace

bool parseDeclaration(const Unit &unit, Spec &spec, std::string &error) {
    error.clear();
    if (unit.items.empty() || !unit.items[0].isText() ||
        unit.items[0].text != "define") {
        return false;
    }
    if (unit.items.size() < 2 || !unit.items[1].isText()) {
        error = "malformed define declaration at " +
                describeLocation(unit.location);
        return false;
    }

    const std::string kind = unit.items[1].text;
    if (kind == "endian") {
        return parseEndianDeclaration(unit, spec, error);
    }
    if (kind == "alignment") {
        return parseAlignmentDeclaration(unit, spec, error);
    }
    if (kind == "space") {
        return parseSpaceDeclaration(unit, spec, error);
    }
    if (kind == "token") {
        return parseTokenDeclaration(unit, spec, error);
    }
    if (kind == "context") {
        return parseContextDeclaration(unit, spec, error);
    }
    if (kind == "bitrange") {
        return parseBitrangeDeclaration(unit, spec, error);
    }
    if (kind == "pcodeop") {
        return parsePcodeopDeclaration(unit, spec, error);
    }
    if (kind == "register") {
        return parseVarnodeDeclaration(unit, spec, "register", error);
    }
    if (looksLikeVarnode(unit.items)) {
        return parseVarnodeDeclaration(unit, spec, kind, error);
    }

    // Unknown declaration form: let the caller preserve it verbatim.
    return false;
}

bool parseAttachment(const Unit &unit, Spec &spec, std::string &error) {
    error.clear();
    if (unit.items.empty() || !unit.items[0].isText() ||
        unit.items[0].text != "attach") {
        return false;
    }
    if (unit.items.size() < 2 || !unit.items[1].isText()) {
        error = "malformed attach directive at " +
                describeLocation(unit.location);
        return false;
    }

    const std::string kind = lowerCopy(unit.items[1].text);
    if (kind != "values" && kind != "names" && kind != "variables") {
        // Unknown attachment kind: keep it for a future revision rather than
        // rejecting the specification.
        return false;
    }

    std::vector<size_t> brackets;
    for (size_t i = 2; i < unit.items.size(); ++i) {
        if (unit.items[i].isGroup() && unit.items[i].group &&
            unit.items[i].group->kind == Group::Kind::Bracket) {
            brackets.push_back(i);
        }
    }
    const size_t firstBracket =
        brackets.empty() ? unit.items.size() : brackets.front();

    std::vector<std::string> prefix;
    for (size_t i = 2; i < firstBracket; ++i) {
        if (!unit.items[i].isText()) {
            continue;
        }
        std::string word = unquote(unit.items[i].text);
        if (word.empty() || word == ",") {
            continue;
        }
        prefix.push_back(word);
    }

    AttachDef attachment;
    attachment.kind = kind;
    attachment.location = unit.location;

    if (kind == "values") {
        if (!brackets.empty()) {
            collectAttachmentList(unit.items[brackets.back()].group,
                                  attachment.values,
                                  &attachment.valueIsString, true);
            if (brackets.size() > 1) {
                for (const std::string &word :
                     groupWords(unit.items[brackets.front()].group)) {
                    attachment.names.push_back(unquote(word));
                }
            } else {
                attachment.names = prefix;
            }
        } else if (prefix.size() > 1) {
            attachment.names.push_back(prefix[0]);
            for (size_t i = 1; i < prefix.size(); ++i) {
                attachment.values.push_back(prefix[i]);
                attachment.valueIsString.push_back(false);
            }
        } else {
            attachment.names = prefix;
        }
    } else {
        if (!brackets.empty()) {
            for (const std::string &word :
                 groupWords(unit.items[brackets.front()].group)) {
                attachment.names.push_back(unquote(word));
            }
            if (brackets.size() > 1) {
                collectAttachmentList(unit.items[brackets[1]].group,
                                      attachment.values,
                                      &attachment.valueIsString, true);
            } else {
                // Values may also be written as a bare trailing list.
                for (size_t i = brackets.front() + 1;
                     i < unit.items.size(); ++i) {
                    if (!unit.items[i].isText() ||
                        unit.items[i].text == ",") {
                        continue;
                    }
                    std::string word = unit.items[i].text;
                    if (isQuoted(word)) {
                        attachment.values.push_back(unquote(word));
                        attachment.valueIsString.push_back(true);
                    } else {
                        attachment.values.push_back(unquote(word));
                        attachment.valueIsString.push_back(false);
                    }
                }
            }
        } else if (!prefix.empty()) {
            attachment.names.push_back(prefix.front());
            for (size_t i = 1; i < prefix.size(); ++i) {
                attachment.values.push_back(prefix[i]);
                attachment.valueIsString.push_back(false);
            }
        }
    }

    if (attachment.valueIsString.size() < attachment.values.size()) {
        attachment.valueIsString.resize(attachment.values.size(), false);
    }

    spec.attachments.push_back(std::move(attachment));
    return true;
}

} // namespace sleigh
