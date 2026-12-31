// runtime.h — Script runtime interface for multi-language support
#ifndef DOMHTTP_RUNTIME_H
#define DOMHTTP_RUNTIME_H

#include <string>
#include <string_view>
#include <memory>
#include <functional>
#include "domhttp/request.h"
#include "domhttp/response.h"

namespace domhttp {

class Runtime {
public:
    virtual ~Runtime() = default;

    virtual std::string name() const = 0;
    virtual bool load_program(std::string_view name, std::string_view source) = 0;
    virtual std::optional<Response> execute(std::string_view name, const Request& req) = 0;
    virtual bool has_program(std::string_view name) const = 0;
};

using RuntimePtr = std::unique_ptr<Runtime>;
using RuntimeFactory = std::function<RuntimePtr()>;

} // namespace domhttp

#endif
