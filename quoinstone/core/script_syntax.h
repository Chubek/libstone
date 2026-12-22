#ifndef QUOTEX_SCRIPT_SYNTAX_H
#define QUOTEX_SCRIPT_SYNTAX_H

#include "source_commands.h"

#include <stdexcept>
#include <string>

namespace quotex {

// Before a source transform, braced arguments to the explicit scripting
// commands are foreign-language text. Afterward no script commands may remain.
inline void check_script_syntax(std::string_view text, bool before_transform = false) {
    std::size_t pos = 0;
    std::string_view command;
    while (source::next_control_word(text, pos, command)) {
        if (command == "begin" || command == "end") {
            auto arg = pos;
            source::skip_space(text, arg);
            if (text.substr(arg, 7) == "{domil}" ||
                text.substr(arg, 11) == "{domscript}") {
                throw std::runtime_error(
                    "obsolete Domscript environment \\" + std::string(command) +
                    std::string(text.substr(arg, text.find('}', arg) - arg + 1)) +
                    "; rewrite the block in TeX or use an explicit CCAMR or Xtl source transform");
            }
        }
        if (command == "quoinccamr" || command == "quoinclass" ||
            command == "quoinpackage" || command == "quoinxtl" ||
            command == "quoinxtlclass" || command == "quoinxtlpackage") {
            if (!before_transform) {
                throw std::runtime_error("unexpanded script command \\" + std::string(command) +
                                         "; configure its source transform");
            }
            auto arg = pos;
            source::skip_space(text, arg);
            std::string_view body;
            if (source::group(text, arg, '{', '}', body)) pos = arg;
        }
    }
}

} // namespace quotex

#endif
