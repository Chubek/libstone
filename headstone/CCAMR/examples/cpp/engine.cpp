#include <ccamr/ccamr.hpp>

#include <cstdint>
#include <iostream>
#include <variant>

namespace {

ccamr::Value even(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span where) {
    std::int64_t number = 0;
    if (args.size() != 1 || !ccamr::tointeger(args[0], number))
        ccamr::raise(ccamr::ErrorKind::invalid_argument, where, "is_even expects one integer");
    return ccamr::Value(number % 2 == 0);
}

bool succeeded(const ccamr::EmbedResult& result) {
    if (result.ok()) return true;
    std::cerr << result.span.begin.line << ':' << result.span.begin.column
              << ": " << result.message << '\n';
    return false;
}

} // namespace

int main() {
    ccamr::StateOptions options;
    options.check_types = true;
    ccamr::Engine engine(options);
    if (!succeeded(engine.register_function("is_even", even)) ||
        !succeeded(engine.set_global("start", ccamr::Value(std::int64_t{40}))))
        return 1;

    ccamr::Program program;
    if (!succeeded(engine.compile("local n: Int64 = start + 2; assert(is_even(n)); return n",
                                  program)))
        return 1;
    const auto result = engine.execute(program);
    if (!succeeded(result)) return 1;
    std::cout << "Lua returned " << std::get<std::int64_t>(result.value.storage()) << '\n';

    const auto rejected = engine.eval("local n: Int64 = '42'; return n");
    if (rejected.status != ccamr::Status::compile_error) return 1;
    std::cout << "Expected diagnostic: " << rejected.message << '\n';
}
