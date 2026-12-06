// C ABI implementation and parse orchestration for the SLEIGH companion.
//
// Each public query returns a thread-local buffer: `ok()` replaces the result
// and clears the error, `failure()` clears the result and records the error.
// Returned pointers stay valid until the next call on the same thread.
#include "SleighApi.h"

#include "SleighInternal.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace sleigh {
namespace {

thread_local std::string threadResult;
thread_local std::string threadError;

const char *ok(std::string value) {
    threadResult = std::move(value);
    threadError.clear();
    return threadResult.c_str();
}

const char *failure(const std::string &message) {
    threadResult.clear();
    threadError = message;
    return "";
}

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

std::string withoutQuotes(const std::string &text) {
    if (text.size() >= 2) {
        const char first = text.front();
        if ((first == '"' || first == '\'') && text.back() == first) {
            return text.substr(1, text.size() - 2);
        }
    }
    return text;
}

std::string withFile(const std::string &file, const std::string &message) {
    if (file.empty()) {
        return message;
    }
    return file + ": " + message;
}

std::string withLocation(const Location &location,
                         const std::string &message) {
    std::string prefix = location.file;
    if (location.line > 0) {
        if (!prefix.empty()) {
            prefix.push_back(':');
        }
        prefix += std::to_string(location.line);
        if (location.column > 0) {
            prefix.push_back(':');
            prefix += std::to_string(location.column);
        }
    }
    if (prefix.empty()) {
        return message;
    }
    return prefix + ": " + message;
}

bool containsNul(const std::string &text) {
    return text.find('\0') != std::string::npos;
}

// Include paths are documented as colon separated in SleighApi.h; newlines
// are also accepted because the .llsynth wrapper historically described them
// that way.  Empty entries are ignored.
std::vector<std::string> splitIncludePaths(const std::string &text) {
    std::vector<std::string> paths;
    std::string current;
    const auto flush = [&]() {
        std::string entry = trim(current);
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

// `defines` is newline separated.  `NAME=VALUE` assigns VALUE (one layer of
// matching quotes is removed); a bare NAME defines an empty value.  Blank
// lines and lines starting with '#' are ignored.
std::map<std::string, std::string> parseDefines(const std::string &text) {
    std::map<std::string, std::string> defines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        const std::string line = trim(
            text.substr(start, end == std::string::npos ? std::string::npos
                                                        : end - start));
        if (!line.empty() && line[0] != '#') {
            const std::size_t equals = line.find('=');
            if (equals == std::string::npos) {
                defines[line] = "";
            } else {
                const std::string name = trim(line.substr(0, equals));
                const std::string value =
                    withoutQuotes(trim(line.substr(equals + 1)));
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

// Collect `@include "target"` / `@include <target>` directives from the
// original source.  The preprocessor consumes them before lexing, so this is
// the only place that can record what the source requested.
std::vector<std::string> scanIncludes(const std::string &source) {
    std::vector<std::string> includes;
    std::istringstream stream(source);
    std::string line;
    const std::string directive = "@include";
    while (std::getline(stream, line)) {
        std::size_t index = 0;
        while (index < line.size() &&
               std::isspace(static_cast<unsigned char>(line[index])) != 0) {
            ++index;
        }
        if (line.compare(index, directive.size(), directive) != 0) {
            continue;
        }
        index += directive.size();
        if (index < line.size() &&
            std::isspace(static_cast<unsigned char>(line[index])) == 0) {
            continue;
        }
        while (index < line.size() &&
               std::isspace(static_cast<unsigned char>(line[index])) != 0) {
            ++index;
        }
        if (index >= line.size()) {
            continue;
        }
        const char opener = line[index];
        char closer = '\0';
        if (opener == '"') {
            closer = '"';
        } else if (opener == '<') {
            closer = '>';
        } else {
            continue;
        }
        const std::size_t close = line.find(closer, index + 1);
        if (close == std::string::npos) {
            continue;
        }
        const std::string target = line.substr(index + 1, close - index - 1);
        if (!target.empty()) {
            includes.push_back(target);
        }
    }
    return includes;
}

bool readFile(const std::string &path, std::string &out, std::string &error) {
    std::ifstream stream(path.c_str(), std::ios::binary);
    if (!stream) {
        error = withFile(path, "cannot open file");
        return false;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    if (stream.bad()) {
        error = withFile(path, "cannot read file");
        return false;
    }
    out = buffer.str();
    if (containsNul(out)) {
        error = withFile(path, "source contains a NUL byte");
        return false;
    }
    return true;
}

using Handler = bool (*)(const Unit &, Spec &, std::string &);

// Try each top-level parser in turn.  A handler returning false with an empty
// error means "not my construct"; false with a non-empty error is fatal.
bool dispatchUnit(const Unit &unit, Spec &spec, std::string &error) {
    static const Handler handlers[] = {
        parseDeclaration, parseAttachment, parseMacro, parseWithBlock,
        parseConstructor,
    };
    for (Handler handler : handlers) {
        error.clear();
        if (handler(unit, spec, error)) {
            return true;
        }
        if (!error.empty()) {
            return false;
        }
    }
    // Nothing modelled this unit: keep its flattened text so the output is
    // still lossless for constructs the structural parsers do not handle.
    spec.rawDefinitions.push_back(flatten(unit.items));
    return true;
}

bool parseSource(const std::string &source, const std::string &filename,
                 const std::vector<std::string> &includePaths,
                 const std::map<std::string, std::string> &defines, Spec &spec,
                 std::string &error) {
    if (containsNul(source)) {
        error = withFile(filename, "source contains a NUL byte");
        return false;
    }

    spec = Spec();
    spec.source = source;
    spec.file = filename;
    spec.defines = defines;
    spec.includes = scanIncludes(source);

    std::string expanded;
    if (!preprocess(source, filename, includePaths, defines, expanded, error)) {
        if (error.empty()) {
            error = withFile(filename, "preprocessing failed");
        }
        return false;
    }

    std::vector<Token> tokens;
    if (!lex(expanded, filename, tokens, error)) {
        if (error.empty()) {
            error = withFile(filename, "lexing failed");
        }
        return false;
    }

    std::vector<Unit> units;
    std::vector<std::string> unitIncludes;
    if (!parseUnits(tokens, units, unitIncludes, error)) {
        if (error.empty()) {
            error = withFile(filename, "parsing failed");
        }
        return false;
    }
    for (const std::string &include : unitIncludes) {
        if (std::find(spec.includes.begin(), spec.includes.end(), include) ==
            spec.includes.end()) {
            spec.includes.push_back(include);
        }
    }

    for (const Unit &unit : units) {
        std::string unitError;
        if (!dispatchUnit(unit, spec, unitError)) {
            error = unitError.empty()
                        ? withLocation(unit.location, "could not parse statement")
                        : unitError;
            return false;
        }
    }
    return true;
}

template <typename Function>
const char *guarded(Function &&function) noexcept {
    try {
        return function();
    } catch (const std::exception &exception) {
        return failure(std::string("internal error: ") + exception.what());
    } catch (...) {
        return failure("internal error: unknown exception");
    }
}

} // namespace

const char *storeResult(std::string value) {
    return ok(std::move(value));
}

const char *storeFailure(const std::string &message) {
    return failure(message);
}

bool readInputFile(const std::string &path, std::string &out,
                   std::string &error) {
    return readFile(path, out, error);
}

bool loadSpec(const std::string &source, const std::string &filename,
              const std::vector<std::string> &includePaths,
              const std::map<std::string, std::string> &defines, Spec &spec,
              std::string &error) {
    return parseSource(source, filename, includePaths, defines, spec, error);
}

const std::string &lastError() {
    return threadError;
}

void setLastError(const std::string &message) {
    threadError = message;
    threadResult.clear();
}

void clearLastError() {
    threadError.clear();
}

} // namespace sleigh

extern "C" {

const char *llsynth_sleigh_version(void) {
    sleigh::clearLastError();
    return "1.0.0";
}

const char *llsynth_sleigh_preprocess(const char *source, const char *filename,
                                      const char *include_paths,
                                      const char *defines) {
    return sleigh::guarded([&]() -> const char * {
        const std::string text = source ? source : "";
        const std::string file = filename ? filename : "";
        if (sleigh::containsNul(text)) {
            return sleigh::failure(
                sleigh::withFile(file, "source contains a NUL byte"));
        }
        const std::vector<std::string> paths =
            sleigh::splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            sleigh::parseDefines(defines ? defines : "");
        std::string expanded;
        std::string error;
        if (!sleigh::preprocess(text, file, paths, macros, expanded, error)) {
            return sleigh::failure(
                error.empty() ? sleigh::withFile(file, "preprocessing failed")
                              : error);
        }
        return sleigh::ok(std::move(expanded));
    });
}

const char *llsynth_sleigh_preprocess_file(const char *path,
                                           const char *include_paths,
                                           const char *defines) {
    return sleigh::guarded([&]() -> const char * {
        const std::string file = path ? path : "";
        if (file.empty()) {
            return sleigh::failure("preprocess_file: missing path");
        }
        std::string text;
        std::string error;
        if (!sleigh::readFile(file, text, error)) {
            return sleigh::failure(error);
        }
        const std::vector<std::string> paths =
            sleigh::splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            sleigh::parseDefines(defines ? defines : "");
        std::string expanded;
        if (!sleigh::preprocess(text, file, paths, macros, expanded, error)) {
            return sleigh::failure(
                error.empty() ? sleigh::withFile(file, "preprocessing failed")
                              : error);
        }
        return sleigh::ok(std::move(expanded));
    });
}

const char *llsynth_sleigh_lex(const char *source, const char *filename) {
    return sleigh::guarded([&]() -> const char * {
        const std::string text = source ? source : "";
        const std::string file = filename ? filename : "";
        if (sleigh::containsNul(text)) {
            return sleigh::failure(
                sleigh::withFile(file, "source contains a NUL byte"));
        }
        std::vector<sleigh::Token> tokens;
        std::string error;
        if (!sleigh::lex(text, file, tokens, error)) {
            return sleigh::failure(
                error.empty() ? sleigh::withFile(file, "lexing failed") : error);
        }
        return sleigh::ok(sleigh::tokensToJson(tokens));
    });
}

const char *llsynth_sleigh_parse(const char *source, const char *filename,
                                 const char *include_paths,
                                 const char *defines) {
    return sleigh::guarded([&]() -> const char * {
        const std::string text = source ? source : "";
        const std::string file = filename ? filename : "";
        if (sleigh::containsNul(text)) {
            return sleigh::failure(
                sleigh::withFile(file, "source contains a NUL byte"));
        }
        const std::vector<std::string> paths =
            sleigh::splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            sleigh::parseDefines(defines ? defines : "");
        sleigh::Spec spec;
        std::string error;
        if (!sleigh::parseSource(text, file, paths, macros, spec, error)) {
            return sleigh::failure(error);
        }
        return sleigh::ok(sleigh::toJson(spec));
    });
}

const char *llsynth_sleigh_parse_file(const char *path,
                                      const char *include_paths,
                                      const char *defines) {
    return sleigh::guarded([&]() -> const char * {
        const std::string file = path ? path : "";
        if (file.empty()) {
            return sleigh::failure("parse_file: missing path");
        }
        std::string text;
        std::string error;
        if (!sleigh::readFile(file, text, error)) {
            return sleigh::failure(error);
        }
        const std::vector<std::string> paths =
            sleigh::splitIncludePaths(include_paths ? include_paths : "");
        const std::map<std::string, std::string> macros =
            sleigh::parseDefines(defines ? defines : "");
        sleigh::Spec spec;
        if (!sleigh::parseSource(text, file, paths, macros, spec, error)) {
            return sleigh::failure(error);
        }
        return sleigh::ok(sleigh::toJson(spec));
    });
}

const char *llsynth_sleigh_error(void) {
    return sleigh::threadError.c_str();
}

} // extern "C"
