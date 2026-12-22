#ifndef QUOINLATEX_H
#define QUOINLATEX_H

#include "../sdk/quointex_sdk.h"

#include <cctype>
#include <string>

namespace quoinlatex {

// A source-level LaTeX-inspired profile, not a classic LaTeX format.
class Runtime {
public:
    Runtime() {
        sdk_.add_transform(strip_document_wrappers);
        sdk_.define("documentclass", "", {"options", "class"});
        sdk_.define("textbf", "#1", {"text"});
        sdk_.define("textit", "#1", {"text"});
        sdk_.define("emph", "#1", {"text"});
        sdk_.define("texttt", "#1", {"text"});
        sdk_.define("section", "\n#1\n", {"title"});
        sdk_.define("subsection", "\n#1\n", {"title"});
        sdk_.define("par", "\n\n");
    }

    quointex::SDK& sdk() { return sdk_; }
    std::string prepare(const std::string& source) { return sdk_.prepare(source); }
    bool compile(const std::string& source, const quointex::SDK::Compiler& compiler) {
        return sdk_.compile(source, compiler);
    }

private:
    static std::string strip_document_wrappers(const std::string& source) {
        std::string result;
        for (std::size_t i = 0; i < source.size();) {
            if (source[i] == '%') {
                auto end = source.find('\n', i);
                if (end == std::string::npos) {
                    result.append(source, i, std::string::npos);
                    break;
                }
                result.append(source, i, end - i + 1);
                i = end + 1;
                continue;
            }
            if (source[i] != '\\') {
                result.push_back(source[i++]);
                continue;
            }
            std::size_t end = i + 1;
            if (end < source.size() &&
                std::isalpha(static_cast<unsigned char>(source[end]))) {
                while (end < source.size() &&
                       std::isalpha(static_cast<unsigned char>(source[end]))) ++end;
            } else if (end < source.size()) {
                ++end;
            }
            const auto command = source.substr(i + 1, end - i - 1);
            std::size_t arg = end;
            while (arg < source.size() &&
                   std::isspace(static_cast<unsigned char>(source[arg]))) ++arg;
            if ((command == "begin" || command == "end") &&
                source.compare(arg, 10, "{document}") == 0) {
                i = arg + 10;
            } else {
                result.append(source, i, end - i);
                i = end;
            }
        }
        return result;
    }

    quointex::SDK sdk_;
};

} // namespace quoinlatex

#endif
