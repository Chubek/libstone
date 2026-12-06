// Deterministic port of DomSLEIGH's SLEIGH preprocessor.
//
// Supported directives: @define, @undef, @ifdef, @ifndef, @if, @elif, @else,
// @endif, and @include.  Macro references may be written as $(NAME), ${NAME},
// or as a bare identifier.  Expansion is iterative with a 32-pass cap and
// detects self-referential definitions instead of spinning.
#include "SleighInternal.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace sleigh {
namespace {

namespace fs = std::filesystem;

constexpr int kMaxExpansionPasses = 32;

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

std::string trimRightCopy(const std::string &text) {
    size_t end = text.size();
    while (end > 0 &&
           std::isspace(static_cast<unsigned char>(text[end - 1])) != 0) {
        --end;
    }
    return text.substr(0, end);
}

std::string stripQuotes(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && text[begin] == '"') {
        ++begin;
    }
    while (end > begin && text[end - 1] == '"') {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string describe(const std::string &file, int line) {
    std::string text;
    if (!file.empty()) {
        text += file;
        text += ':';
    }
    text += std::to_string(line);
    return text;
}

std::string normalizeNewlines(const std::string &source) {
    std::string normalized;
    normalized.reserve(source.size());
    for (size_t i = 0; i < source.size(); ++i) {
        char c = source[i];
        if (c == '\r') {
            if (i + 1 < source.size() && source[i + 1] == '\n') {
                ++i;
            }
            normalized.push_back('\n');
        } else {
            normalized.push_back(c);
        }
    }
    return normalized;
}

bool isNameStart(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool isNameContinue(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

// Expand $(NAME) and ${NAME} references.  Inside directive arguments
// (`expandBare`) bare identifiers are also substituted, which is how DomSLEIGH
// and Ghidra's condition expressions behave.  Ordinary source lines are never
// rewritten by bare name: real specs use identifiers that share a macro's name
// (8051's `CY` operand versus `@define CY "PSW[7,1]"`) and expanding them would
// corrupt the instruction patterns.
bool expandText(const std::string &value,
                const std::map<std::string, std::string> &macros,
                std::string &result, std::string &error,
                const std::string &context, bool expandBare) {
    std::string current = value;
    std::set<std::string> seen;

    for (int pass = 0; pass < kMaxExpansionPasses; ++pass) {
        std::string next;
        next.reserve(current.size());
        size_t i = 0;
        while (i < current.size()) {
            char c = current[i];

            // String literals are copied verbatim.  Ghidra definitions such
            // as `@define XN "XN"` are common and would otherwise keep
            // rewriting their own name inside the quotes forever.
            if (c == '"') {
                size_t end = i + 1;
                bool escaped = false;
                while (end < current.size()) {
                    char d = current[end];
                    if (escaped) {
                        escaped = false;
                    } else if (d == '\\') {
                        escaped = true;
                    } else if (d == '"') {
                        ++end;
                        break;
                    }
                    ++end;
                }
                next.append(current, i, end - i);
                i = end;
                continue;
            }

            if (c == '$' && i + 1 < current.size() &&
                (current[i + 1] == '(' || current[i + 1] == '{')) {
                char close = current[i + 1] == '(' ? ')' : '}';
                size_t nameStart = i + 2;
                if (nameStart < current.size() &&
                    isNameStart(current[nameStart])) {
                    size_t end = nameStart + 1;
                    while (end < current.size() &&
                           isNameContinue(current[end])) {
                        ++end;
                    }
                    if (end < current.size() && current[end] == close) {
                        std::string name =
                            current.substr(nameStart, end - nameStart);
                        auto found = macros.find(name);
                        if (found != macros.end()) {
                            next += found->second;
                        } else {
                            next += current.substr(i, end - i + 1);
                        }
                        i = end + 1;
                        continue;
                    }
                }
                next.push_back(c);
                ++i;
                continue;
            }

            if (isNameStart(c)) {
                size_t end = i + 1;
                while (end < current.size() && isNameContinue(current[end])) {
                    ++end;
                }
                std::string name = current.substr(i, end - i);
                auto found = expandBare ? macros.find(name) : macros.end();
                if (found != macros.end()) {
                    next += found->second;
                } else {
                    next += name;
                }
                i = end;
                continue;
            }

            next.push_back(c);
            ++i;
        }

        if (next == current) {
            result = std::move(next);
            return true;
        }
        if (!seen.insert(next).second) {
            error = "macro expansion cycle detected in " + context;
            return false;
        }
        current = std::move(next);
    }

    error = "macro expansion did not converge in " + context;
    return false;
}

// Remove outer parentheses only when they enclose the whole expression.
std::string stripOuterParens(std::string text) {
    for (;;) {
        text = trimCopy(text);
        if (text.size() < 2 || text.front() != '(' || text.back() != ')') {
            return text;
        }
        int depth = 0;
        bool encloses = true;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '(') {
                ++depth;
            } else if (text[i] == ')') {
                --depth;
                if (depth == 0 && i + 1 != text.size()) {
                    encloses = false;
                    break;
                }
            }
            if (depth < 0) {
                encloses = false;
                break;
            }
        }
        if (!encloses || depth != 0) {
            return text;
        }
        text = text.substr(1, text.size() - 2);
    }
}

bool parseDefinedCall(const std::string &text, std::string &name) {
    std::string candidate = trimCopy(text);
    const std::string keyword = "defined";
    if (candidate.compare(0, keyword.size(), keyword) != 0) {
        return false;
    }
    size_t i = keyword.size();
    while (i < candidate.size() &&
           std::isspace(static_cast<unsigned char>(candidate[i])) != 0) {
        ++i;
    }
    if (i >= candidate.size() || candidate[i] != '(') {
        return false;
    }
    ++i;
    while (i < candidate.size() &&
           std::isspace(static_cast<unsigned char>(candidate[i])) != 0) {
        ++i;
    }
    size_t begin = i;
    while (i < candidate.size() && isNameContinue(candidate[i])) {
        ++i;
    }
    if (begin == i) {
        return false;
    }
    name = candidate.substr(begin, i - begin);
    while (i < candidate.size() &&
           std::isspace(static_cast<unsigned char>(candidate[i])) != 0) {
        ++i;
    }
    if (i >= candidate.size() || candidate[i] != ')') {
        return false;
    }
    ++i;
    while (i < candidate.size() &&
           std::isspace(static_cast<unsigned char>(candidate[i])) != 0) {
        ++i;
    }
    return i == candidate.size();
}

bool conditionAtom(const std::string &expression,
                   const std::map<std::string, std::string> &macros,
                   bool &value, std::string &error,
                   const std::string &context) {
    std::string part = trimCopy(expression);
    if (part.empty()) {
        value = false;
        return true;
    }

    if (part.size() >= 1 && part[0] == '!' &&
        (part.size() < 2 || part[1] != '=')) {
        bool inner = false;
        if (!conditionAtom(part.substr(1), macros, inner, error, context)) {
            return false;
        }
        value = !inner;
        return true;
    }

    std::string definedName;
    if (parseDefinedCall(part, definedName)) {
        value = macros.find(definedName) != macros.end();
        return true;
    }

    part = stripOuterParens(part);
    if (parseDefinedCall(part, definedName)) {
        value = macros.find(definedName) != macros.end();
        return true;
    }

    size_t equal = part.find("==");
    if (equal != std::string::npos) {
        std::string left = trimCopy(part.substr(0, equal));
        std::string right = trimCopy(part.substr(equal + 2));
        std::string expandedLeft;
        std::string expandedRight;
        if (!expandText(left, macros, expandedLeft, error, context, true) ||
            !expandText(right, macros, expandedRight, error, context, true)) {
            return false;
        }
        value = stripQuotes(trimCopy(expandedLeft)) ==
                stripQuotes(trimCopy(expandedRight));
        return true;
    }

    size_t notEqual = part.find("!=");
    if (notEqual != std::string::npos) {
        std::string left = trimCopy(part.substr(0, notEqual));
        std::string right = trimCopy(part.substr(notEqual + 2));
        std::string expandedLeft;
        std::string expandedRight;
        if (!expandText(left, macros, expandedLeft, error, context, true) ||
            !expandText(right, macros, expandedRight, error, context, true)) {
            return false;
        }
        value = stripQuotes(trimCopy(expandedLeft)) !=
                stripQuotes(trimCopy(expandedRight));
        return true;
    }

    std::string expanded;
    if (!expandText(part, macros, expanded, error, context, true)) {
        return false;
    }
    expanded = stripQuotes(trimCopy(expanded));
    value = !(expanded.empty() || expanded == "0" || expanded == "false" ||
              expanded == "False");
    return true;
}

bool evaluateCondition(const std::string &expression,
                       const std::map<std::string, std::string> &macros,
                       bool &value, std::string &error,
                       const std::string &context) {
    value = false;
    size_t orBegin = 0;
    while (orBegin <= expression.size()) {
        size_t orEnd = expression.find("||", orBegin);
        std::string group = expression.substr(
            orBegin, orEnd == std::string::npos ? std::string::npos
                                                : orEnd - orBegin);
        bool groupValue = true;
        size_t andBegin = 0;
        while (andBegin <= group.size()) {
            size_t andEnd = group.find("&&", andBegin);
            std::string atom = group.substr(
                andBegin, andEnd == std::string::npos ? std::string::npos
                                                      : andEnd - andBegin);
            bool atomValue = false;
            if (!conditionAtom(atom, macros, atomValue, error, context)) {
                return false;
            }
            groupValue = groupValue && atomValue;
            if (andEnd == std::string::npos) {
                break;
            }
            andBegin = andEnd + 2;
        }
        value = value || groupValue;
        if (orEnd == std::string::npos) {
            break;
        }
        orBegin = orEnd + 2;
    }
    return true;
}

bool parseDirective(const std::string &line, std::string &name,
                    std::string &argument) {
    size_t i = 0;
    while (i < line.size() &&
           std::isspace(static_cast<unsigned char>(line[i])) != 0) {
        ++i;
    }
    if (i >= line.size() || line[i] != '@') {
        return false;
    }
    ++i;
    if (i >= line.size() || !isNameStart(line[i])) {
        return false;
    }
    size_t begin = i;
    while (i < line.size() && isNameContinue(line[i])) {
        ++i;
    }
    name = line.substr(begin, i - begin);
    size_t afterName = i;
    while (i < line.size() &&
           std::isspace(static_cast<unsigned char>(line[i])) != 0) {
        ++i;
    }
    if (i >= line.size()) {
        argument.clear();
        return true;
    }
    if (i == afterName) {
        // Characters immediately following the directive name make the line
        // ordinary text.
        return false;
    }
    argument = trimCopy(line.substr(i));
    return true;
}

// Strip a trailing `#` comment while honouring quoted strings.  Ghidra treats
// `#` as a comment introducer everywhere, including preprocessor lines.
std::string stripDirectiveComment(const std::string &text) {
    bool inString = false;
    bool escaped = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (inString) {
            if (escaped) {
                escaped = false;
            } else if (c == '\\') {
                escaped = true;
            } else if (c == '"') {
                inString = false;
            }
            continue;
        }
        if (c == '"') {
            inString = true;
            continue;
        }
        if (c == '#' && (i == 0 || std::isspace(
                                       static_cast<unsigned char>(text[i - 1]))
                                      != 0)) {
            return trimRightCopy(text.substr(0, i));
        }
    }
    return text;
}

bool parseIncludeTarget(const std::string &argument, std::string &target) {
    size_t i = 0;
    while (i < argument.size() &&
           std::isspace(static_cast<unsigned char>(argument[i])) != 0) {
        ++i;
    }
    if (i >= argument.size()) {
        return false;
    }
    char open = argument[i];
    if (open != '"' && open != '<') {
        return false;
    }
    char close = open == '<' ? '>' : '"';
    size_t end = argument.find(close, i + 1);
    if (end == std::string::npos || end == i + 1) {
        return false;
    }
    target = argument.substr(i + 1, end - i - 1);
    return true;
}

std::string canonicalPath(const fs::path &path) {
    std::error_code ec;
    fs::path resolved = fs::weakly_canonical(path, ec);
    if (ec) {
        resolved = fs::absolute(path, ec);
        if (ec) {
            return path.lexically_normal().string();
        }
    }
    return resolved.lexically_normal().string();
}

bool readSourceFile(const std::string &path, std::string &source,
                    std::string &error) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec)) {
        error = "cannot read '" + path + "': not a regular file";
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "cannot open '" + path + "'";
        return false;
    }
    std::string contents((std::istreambuf_iterator<char>(input)),
                         std::istreambuf_iterator<char>());
    if (input.bad()) {
        error = "error while reading '" + path + "'";
        return false;
    }
    if (contents.find('\0') != std::string::npos) {
        error = "'" + path + "' contains a NUL byte; expected UTF-8 text";
        return false;
    }
    if (contents.size() >= 3 &&
        static_cast<unsigned char>(contents[0]) == 0xEF &&
        static_cast<unsigned char>(contents[1]) == 0xBB &&
        static_cast<unsigned char>(contents[2]) == 0xBF) {
        contents.erase(0, 3);
    }
    source = std::move(contents);
    return true;
}

bool preprocessInternal(const std::string &source,
                        const std::string &filename,
                        const std::vector<std::string> &includePaths,
                        std::map<std::string, std::string> &macros,
                        std::set<std::string> &includeStack, bool nested,
                        std::string &out, std::string &error);

bool handleInclude(const std::string &argument, const std::string &filename,
                   const std::vector<std::string> &includePaths,
                   std::map<std::string, std::string> &macros,
                   std::set<std::string> &includeStack, int lineNumber,
                   std::string &out, std::string &error) {
    std::string target;
    if (!parseIncludeTarget(argument, target)) {
        error = "malformed @include at " + describe(filename, lineNumber);
        return false;
    }

    std::vector<fs::path> candidates;
    if (!filename.empty()) {
        fs::path base = fs::path(filename).parent_path();
        if (base.empty()) {
            base = ".";
        }
        candidates.push_back(base / target);
    }
    for (const std::string &includePath : includePaths) {
        candidates.push_back(fs::path(includePath) / target);
    }

    fs::path found;
    bool haveFile = false;
    for (const fs::path &candidate : candidates) {
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec)) {
            found = candidate;
            haveFile = true;
            break;
        }
    }
    if (!haveFile) {
        error = "cannot find include '" + target + "' referenced at " +
                describe(filename, lineNumber);
        return false;
    }

    std::string resolved = canonicalPath(found);
    if (includeStack.count(resolved) != 0) {
        error = "include cycle involving '" + target + "' at " +
                describe(filename, lineNumber);
        return false;
    }

    std::string contents;
    if (!readSourceFile(resolved, contents, error)) {
        return false;
    }

    std::set<std::string> nestedStack = includeStack;
    nestedStack.insert(resolved);
    std::string included;
    if (!preprocessInternal(contents, resolved, includePaths, macros,
                            nestedStack, true, included, error)) {
        return false;
    }
    // `included` carries its own trailing newline when the included file ended
    // with one; emit it as a single unit so line accounting stays sane.
    if (!included.empty() && included.back() == '\n') {
        included.pop_back();
    }
    out = included;
    return true;
}

bool preprocessInternal(const std::string &source,
                        const std::string &filename,
                        const std::vector<std::string> &includePaths,
                        std::map<std::string, std::string> &macros,
                        std::set<std::string> &includeStack, bool nested,
                        std::string &out, std::string &error) {
    std::string normalized = normalizeNewlines(source);
    const bool trailingNewline =
        !normalized.empty() && normalized.back() == '\n';

    std::vector<std::string> lines;
    {
        size_t begin = 0;
        while (begin <= normalized.size()) {
            size_t end = normalized.find('\n', begin);
            if (end == std::string::npos) {
                lines.push_back(normalized.substr(begin));
                break;
            }
            lines.push_back(normalized.substr(begin, end - begin));
            begin = end + 1;
            if (begin == normalized.size()) {
                // A trailing newline does not introduce an extra empty line.
                break;
            }
        }
        if (normalized.empty()) {
            lines.clear();
        }
    }

    std::vector<std::string> output;
    std::vector<bool> conditionStack; // enclosing active state
    std::vector<bool> takenStack;     // has a branch of this chain been taken?
    bool active = true;

    for (size_t index = 0; index < lines.size(); ++index) {
        const int lineNumber = static_cast<int>(index) + 1;
        const std::string &raw = lines[index];

        std::string name;
        std::string argument;
        if (!parseDirective(raw, name, argument)) {
            if (active) {
                std::string expanded;
                if (!expandText(raw, macros, expanded, error,
                                describe(filename, lineNumber), false)) {
                    return false;
                }
                output.push_back(std::move(expanded));
            } else {
                output.push_back(std::string());
            }
            continue;
        }

        for (char &c : name) {
            c = static_cast<char>(
                std::tolower(static_cast<unsigned char>(c)));
        }
        argument = stripDirectiveComment(argument);

        if (name == "ifdef" || name == "ifndef" || name == "if") {
            const bool parent = active;
            std::string macro = trimCopy(argument);
            bool condition = false;
            if (name == "ifdef") {
                condition = !macro.empty() && macros.count(macro) != 0;
            } else if (name == "ifndef") {
                condition = !macro.empty() && macros.count(macro) == 0;
            } else {
                if (!evaluateCondition(argument, macros, condition, error,
                                       describe(filename, lineNumber))) {
                    return false;
                }
            }
            conditionStack.push_back(parent);
            takenStack.push_back(parent && condition);
            active = parent && condition;
            output.push_back(std::string());
            continue;
        }

        if (name == "elif") {
            if (conditionStack.empty()) {
                error = "unexpected @elif at " +
                        describe(filename, lineNumber);
                return false;
            }
            bool condition = false;
            if (!evaluateCondition(argument, macros, condition, error,
                                   describe(filename, lineNumber))) {
                return false;
            }
            const bool parent = conditionStack.back();
            const bool alreadyTaken = takenStack.back();
            active = parent && !alreadyTaken && condition;
            takenStack.back() = alreadyTaken || active;
            output.push_back(std::string());
            continue;
        }

        if (name == "else") {
            if (conditionStack.empty()) {
                error = "unexpected @else at " +
                        describe(filename, lineNumber);
                return false;
            }
            const bool parent = conditionStack.back();
            const bool alreadyTaken = takenStack.back();
            active = parent && !alreadyTaken;
            takenStack.back() = true;
            output.push_back(std::string());
            continue;
        }

        if (name == "endif") {
            if (conditionStack.empty()) {
                error = "unexpected @endif at " +
                        describe(filename, lineNumber);
                return false;
            }
            active = conditionStack.back();
            conditionStack.pop_back();
            takenStack.pop_back();
            output.push_back(std::string());
            continue;
        }

        if (!active) {
            output.push_back(std::string());
            continue;
        }

        if (name == "define") {
            size_t split = 0;
            while (split < argument.size() &&
                   std::isspace(static_cast<unsigned char>(argument[split])) ==
                       0) {
                ++split;
            }
            std::string macro = argument.substr(0, split);
            if (macro.empty()) {
                error = "malformed @define at " +
                        describe(filename, lineNumber);
                return false;
            }
            size_t valueBegin = split;
            while (valueBegin < argument.size() &&
                   std::isspace(
                       static_cast<unsigned char>(argument[valueBegin])) != 0) {
                ++valueBegin;
            }
            std::string value = "1";
            if (valueBegin < argument.size()) {
                // Ghidra treats one layer of surrounding quotes as delimiters
                // rather than part of the value: `@define SIZE "4"` expands
                // `$(SIZE)` to `4`, which is what p-code and patterns expect.
                std::string body = stripQuotes(argument.substr(valueBegin));
                std::string expanded;
                if (!expandText(body, macros, expanded, error,
                                describe(filename, lineNumber), true)) {
                    return false;
                }
                value = expanded;
            }
            macros[macro] = value;
            output.push_back(std::string());
            continue;
        }

        if (name == "undef") {
            std::string macro = trimCopy(argument);
            size_t split = 0;
            while (split < macro.size() &&
                   std::isspace(static_cast<unsigned char>(macro[split])) ==
                       0) {
                ++split;
            }
            macro = macro.substr(0, split);
            if (macro.empty()) {
                error = "malformed @undef at " +
                        describe(filename, lineNumber);
                return false;
            }
            macros.erase(macro);
            output.push_back(std::string());
            continue;
        }

        if (name == "include") {
            std::string included;
            if (!handleInclude(argument, filename, includePaths, macros,
                               includeStack, lineNumber, included, error)) {
                return false;
            }
            output.push_back(std::move(included));
            continue;
        }

        // Unknown directive: preserve the line verbatim.  Ghidra's language is
        // extensible and unknown directives should not silently vanish.
        output.push_back(raw);
    }

    if (!conditionStack.empty() && !nested) {
        error = "unterminated conditional directive in " +
                (filename.empty() ? std::string("<source>") : filename);
        return false;
    }

    out.clear();
    for (size_t i = 0; i < output.size(); ++i) {
        if (i != 0) {
            out.push_back('\n');
        }
        out += output[i];
    }
    if (trailingNewline) {
        out.push_back('\n');
    }
    return true;
}

} // namespace

bool preprocess(const std::string &source, const std::string &filename,
                const std::vector<std::string> &includePaths,
                const std::map<std::string, std::string> &defines,
                std::string &out, std::string &error) {
    out.clear();
    error.clear();

    std::map<std::string, std::string> macros(defines.begin(), defines.end());
    std::set<std::string> includeStack;
    if (!filename.empty()) {
        includeStack.insert(canonicalPath(fs::path(filename)));
    }
    return preprocessInternal(source, filename, includePaths, macros,
                              includeStack, false, out, error);
}

bool preprocessFile(const std::string &path,
                    const std::vector<std::string> &includePaths,
                    const std::map<std::string, std::string> &defines,
                    std::string &out, std::string &error) {
    out.clear();
    error.clear();

    std::string source;
    if (!readSourceFile(path, source, error)) {
        return false;
    }
    return preprocess(source, path, includePaths, defines, out, error);
}

} // namespace sleigh
