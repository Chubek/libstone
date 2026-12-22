#include "LibDSL.hpp"
#include "mull/stdlib/Stdlib.hpp"

#include <bit>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

namespace {

// Each string and collection has a 32-bit big-endian size. Model values
// have a one-byte type tag and numbers are big-endian binary64.
class Request {
    std::string_view remaining;

    std::string_view take(std::size_t count) {
        if (count > remaining.size())
            throw mull::Error("truncated NeoTMG request");
        auto part = remaining.substr(0, count);
        remaining.remove_prefix(count);
        return part;
    }

    template<class UInt>
    UInt integer() {
        UInt result = 0;
        for (unsigned char byte : take(sizeof(UInt)))
            result = (result << 8) | byte;
        return result;
    }

public:
    explicit Request(std::string_view bytes) : remaining(bytes) {
        if (take(4) != "NTM2")
            throw mull::Error("incompatible NeoTMG request protocol; rebuild with make mull");
    }

    std::string string() {
        return std::string(take(integer<std::uint32_t>()));
    }

    mull::Value value(unsigned depth = 0) {
        if (depth > 256)
            throw mull::Error("NeoTMG model nesting limit exceeded");
        switch (take(1).front()) {
        case 'z': return {};
        case 't': return true;
        case 'f': return false;
        case 's': return string();
        case 'n': return std::bit_cast<double>(integer<std::uint64_t>());
        case 'a': {
            mull::Value::List values;
            for (auto size = integer<std::uint32_t>(); size != 0; --size)
                values.push_back(value(depth + 1));
            return values;
        }
        case 'o': {
            mull::Value::Object fields;
            for (auto size = integer<std::uint32_t>(); size != 0; --size) {
                auto key = string();
                if (!fields.emplace(std::move(key), value(depth + 1)).second)
                    throw mull::Error("duplicate NeoTMG model member");
            }
            return fields;
        }
        default: throw mull::Error("invalid NeoTMG model tag");
        }
    }

    void finish() const {
        if (!remaining.empty())
            throw mull::Error("trailing bytes in NeoTMG request");
    }
};

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: neo-mull SCRIPT\n";
        return 2;
    }
    try {
        std::string bytes(std::istreambuf_iterator<char>(std::cin), {});
        Request request(bytes);
        mull::Runtime vm;
        mull::stdlib::install(vm);
        vm.stdoutSink = [](std::string_view text) { std::cerr << text; };
        vm.define("data", request.string());
        vm.define("kind", request.string());
        vm.define("model", request.value());
        request.finish();

        auto result = vm.runFile(argv[1]);
        if (result.type() != "string")
            throw mull::Error(std::string(argv[1]) + ": expected a string result, got " + result.type());
        std::cout << result.string() << std::flush;
        if (!std::cout)
            throw mull::Error("could not write result");
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "MuLL: " << e.what() << '\n';
        return 2;
    }
}
