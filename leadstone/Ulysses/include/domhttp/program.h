// program.h — Script-based request handler abstraction
#ifndef DOMHTTP_PROGRAM_H
#define DOMHTTP_PROGRAM_H

#include <string>
#include <string_view>
#include <memory>
#include <optional>
#include "domhttp/request.h"
#include "domhttp/response.h"

namespace domhttp {

class Program {
public:
    virtual ~Program() = default;
    virtual std::optional<Response> handle(const Request& req) = 0;
    virtual std::string_view runtime_name() const = 0;
    virtual std::string_view name() const = 0;
};

using ProgramPtr = std::unique_ptr<Program>;

} // namespace domhttp

#endif
