#pragma once

#include <cctype>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace moonpie::interop {

struct MILParameter {
    std::string type;
    std::string name;
};

struct MILFunction {
    std::string name;
    std::string return_type;
    std::vector<MILParameter> parameters;
};

struct MILModule {
    std::string name;
    std::vector<MILFunction> functions;
};

class MILError : public std::runtime_error {
public:
    explicit MILError(const std::string& message)
        : std::runtime_error(message) {}
};

class MILParser {
public:
    [[nodiscard]] MILModule parse(std::string_view source) const {
        MILModule module;
        std::istringstream stream(std::string{source});
        std::string line;
        std::size_t line_number = 0;

        while (std::getline(stream, line)) {
            ++line_number;
            auto trimmed = trim(line);
            if (trimmed.empty() || trimmed.starts_with('#')) {
                continue;
            }

            if (trimmed.starts_with("module ")) {
                module.name = trim(trimmed.substr(7));
                if (module.name.empty()) {
                    throw MILError("module declaration missing name at line " + std::to_string(line_number));
                }
                continue;
            }

            if (trimmed.starts_with("fn ")) {
                module.functions.push_back(parse_function(trimmed.substr(3), line_number));
                continue;
            }

            throw MILError("unrecognized MIL directive at line " + std::to_string(line_number));
        }

        if (module.name.empty()) {
            throw MILError("module declaration is required");
        }

        return module;
    }

private:
    static std::string trim(std::string_view value) {
        std::size_t begin = 0;
        while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])) != 0) {
            ++begin;
        }

        std::size_t end = value.size();
        while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) {
            --end;
        }

        return std::string{value.substr(begin, end - begin)};
    }

    static MILFunction parse_function(std::string_view body, std::size_t line_number) {
        auto open = body.find('(');
        auto close = body.find(')');
        auto arrow = body.find("->");
        if (open == std::string_view::npos || close == std::string_view::npos || arrow == std::string_view::npos || close < open || arrow < close) {
            throw MILError("invalid function declaration at line " + std::to_string(line_number));
        }

        MILFunction function;
        function.name = trim(body.substr(0, open));
        function.return_type = trim(body.substr(arrow + 2));
        if (function.name.empty() || function.return_type.empty()) {
            throw MILError("function declaration missing name or return type at line " + std::to_string(line_number));
        }

        auto parameter_list = trim(body.substr(open + 1, close - open - 1));
        if (!parameter_list.empty()) {
            std::istringstream parameters(parameter_list);
            std::string item;
            while (std::getline(parameters, item, ',')) {
                auto token = trim(item);
                auto colon = token.find(':');
                if (colon == std::string::npos) {
                    throw MILError("invalid parameter declaration at line " + std::to_string(line_number));
                }

                MILParameter parameter {
                    trim(token.substr(0, colon)),
                    trim(token.substr(colon + 1))
                };

                if (parameter.type.empty() || parameter.name.empty()) {
                    throw MILError("invalid parameter declaration at line " + std::to_string(line_number));
                }

                function.parameters.push_back(std::move(parameter));
            }
        }

        return function;
    }
};

class MILCodeGenerator {
public:
    [[nodiscard]] std::string generate_header(const MILModule& module) const {
        std::ostringstream output;
        output << "#pragma once\n\n";
        output << "namespace moonpie::generated::" << module.name << " {\n";
        for (const auto& function : module.functions) {
            output << function.return_type << ' ' << function.name << '(';
            for (std::size_t index = 0; index < function.parameters.size(); ++index) {
                const auto& parameter = function.parameters[index];
                if (index != 0) {
                    output << ", ";
                }
                output << parameter.type << ' ' << parameter.name;
            }
            output << ");\n";
        }
        output << "} // namespace moonpie::generated::" << module.name << "\n";
        return output.str();
    }
};

inline std::string generate_header_from_mil(std::string_view source) {
    MILParser parser;
    MILCodeGenerator generator;
    return generator.generate_header(parser.parse(source));
}

} // namespace moonpie::interop
