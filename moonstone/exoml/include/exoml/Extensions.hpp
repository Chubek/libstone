#pragma once
#include "AutoBind.hpp"
#include <memory>

namespace moonstone::exoml {
// The host must supply the exact ABI signature of each trusted symbol.
class SharedLibrary {
    std::shared_ptr<void> handle_;
    void *resolve(const std::string &symbol) const;
public:
    explicit SharedLibrary(const std::string &path);

    template<class R, class... Args>
    void bind(Interpreter &vm, std::string service, const std::string &symbol,
              NativeOptions options = {}) const {
        auto fn = reinterpret_cast<R (*)(Args...)>(resolve(symbol));
        // Retain the library in every copy of the service.
        bind_native(vm, std::move(service),
                    [owner = handle_, fn](Args... args) -> R {
                        return fn(std::forward<Args>(args)...);
                    }, std::move(options));
    }
};

struct PegNode {
    std::string name;
    std::size_t begin, end; // half-open token indices
    std::vector<PegNode> children;
};
using PegLexer = std::function<std::vector<std::string>(std::string_view)>;
using PegAction = std::function<Value(std::string_view, const PegNode &)>;
// Without an action, return whether the entire input matched.
// With an action, reject malformed input before invoking user code.
void bind_peg(Interpreter &vm, std::string service, std::string_view grammar,
              PegLexer lexer, PegAction action = {}, bool privileged = false);
}
