#include <exoml/Extensions.hpp>
#include "objchain/shared.h"
#include "liblr/PEG.hpp"
#include <stdexcept>

namespace moonstone::exoml {
SharedLibrary::SharedLibrary(const std::string &path) {
    if (path.find('\0') != std::string::npos)
        throw std::invalid_argument("NUL in library path");
    char error[1024];
    auto handle = oc_shared_open(path.c_str(), error, sizeof error);
    if (!handle) throw std::runtime_error(error);
    handle_.reset(handle, oc_shared_close);
}

void *SharedLibrary::resolve(const std::string &symbol) const {
    if (symbol.find('\0') != std::string::npos)
        throw std::invalid_argument("NUL in symbol name");
    char error[1024];
    auto address = oc_shared_symbol(handle_.get(), symbol.c_str(), error, sizeof error);
    if (!address) throw std::runtime_error(error);
    return address;
}

namespace {
namespace lr = firestone::lr;
PegNode convert(const lr::Grammar &grammar, const lr::ParseNode &node) {
    PegNode result{grammar.symbols().at(node.symbol).name, node.begin, node.end, {}};
    for (const auto &child : node.children)
        result.children.push_back(convert(grammar, child));
    return result;
}
}

void bind_peg(Interpreter &vm, std::string service, std::string_view grammar,
              PegLexer lexer, PegAction action, bool privileged) {
    if (!lexer || grammar.find('\0') != std::string_view::npos)
        throw std::invalid_argument("invalid PEG lexer or grammar");
    auto parser = std::make_shared<lr::PEG>(lr::readEBNF(grammar));
    NativeOptions options;
    options.privileged = privileged;
    bind_native(vm, std::move(service),
        [parser, lexer = std::move(lexer), action = std::move(action)]
        (std::string_view input) -> Value {
            auto reject = [&](std::size_t index) -> Value {
                if (action) throw std::invalid_argument("PEG mismatch at token " + std::to_string(index));
                return false;
            };
            std::vector<lr::Symbol> tokens;
            for (const auto &name : lexer(input)) {
                if (tokens.size() >= 65536) throw std::length_error("PEG token limit");
                auto id = parser->grammar().findTerminal(name);
                if (!id || *id == parser->grammar().eof()) return reject(tokens.size());
                tokens.push_back(*id);
            }
            std::size_t farthest = 0, budget = 1000000;
            auto tree = parser->parsePrefix(tokens, 0, &farthest, &budget, 512);
            if (!tree || tree->end != tokens.size()) return reject(tree ? tree->end : farthest);
            if (!action) return true;
            return action(input, convert(parser->grammar(), *tree));
        }, std::move(options));
}
}
