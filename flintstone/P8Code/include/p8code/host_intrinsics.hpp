#pragma once
#include "model.hpp"
#include <chrono>
#include <cstdio>
#include <functional>

namespace p8code {
// These numbers and signatures are part of the CAL.HOST wire ABI.
enum class HostIntrinsic : Id {
    monotonic_ns = 0,
    unix_seconds = 1,
    stdin_read_byte = 2,
    stdout_write_byte = 3,
    stderr_write_byte = 4,
    stdout_flush = 5,
    stderr_flush = 6,
};

struct HostIntrinsicInfo {
    HostIntrinsic id;
    std::string_view name;
    Id parameter; // none means no parameter
    Id result;
};

inline constexpr HostIntrinsicInfo host_intrinsics[] = {
    {HostIntrinsic::monotonic_ns, "monotonic_ns", none, u64},
    {HostIntrinsic::unix_seconds, "unix_seconds", none, i64},
    {HostIntrinsic::stdin_read_byte, "stdin_read_byte", none, i32},
    {HostIntrinsic::stdout_write_byte, "stdout_write_byte", u8, boolean},
    {HostIntrinsic::stderr_write_byte, "stderr_write_byte", u8, boolean},
    {HostIntrinsic::stdout_flush, "stdout_flush", none, boolean},
    {HostIntrinsic::stderr_flush, "stderr_flush", none, boolean},
};

inline constexpr const HostIntrinsicInfo* lookup_host_intrinsic(Id id) {
    for (const auto& entry : host_intrinsics)
        if (static_cast<Id>(entry.id) == id) return &entry;
    return nullptr;
}

inline constexpr const HostIntrinsicInfo* lookup_host_intrinsic(std::string_view name) {
    for (const auto& entry : host_intrinsics)
        if (entry.name == name) return &entry;
    return nullptr;
}

inline constexpr Word host_read_eof = static_cast<std::uint32_t>(-1);
inline constexpr Word host_read_error = static_cast<std::uint32_t>(-2);

// The VM passes zero for a zero-argument intrinsic. Values are canonical P8
// words, including zero extension of signed results narrower than a Word.
using HostIntrinsicCallback = std::function<Word(Word)>;

// Each adapter grants just one intrinsic, and uses only the supplied stream.
// The embedder keeps that stream open and configures its mode. Stream adapters
// are synchronous and can block; the embedder can use its own callbacks instead.
inline HostIntrinsicCallback make_host_intrinsic(HostIntrinsic id, std::FILE* stream = nullptr) {
    using I = HostIntrinsic;
    switch (id) {
    case I::monotonic_ns: {
        using Clock = std::chrono::steady_clock;
        using Nanoseconds = std::chrono::duration<long double, std::nano>;
        const auto origin = Nanoseconds(Clock::now().time_since_epoch());
        return [origin](Word) -> Word {
            const auto elapsed = (Nanoseconds(Clock::now().time_since_epoch()) - origin).count();
            if (elapsed <= 0) return 0;
            if (elapsed >= static_cast<long double>(std::numeric_limits<Word>::max()))
                return std::numeric_limits<Word>::max();
            return static_cast<Word>(elapsed);
        };
    }
    case I::unix_seconds:
        return [](Word) -> Word {
            using Seconds = std::chrono::duration<std::int64_t>;
            return static_cast<Word>(std::chrono::floor<Seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count());
        };
    case I::stdin_read_byte:
        require(stream != nullptr, "host byte read requires an input stream");
        return [stream](Word) -> Word {
            const int byte = std::fgetc(stream);
            if (byte == EOF) return std::ferror(stream) ? host_read_error : host_read_eof;
            if (byte < 0 || byte > 255) return host_read_error;
            return static_cast<Word>(byte);
        };
    case I::stdout_write_byte:
    case I::stderr_write_byte:
        require(stream != nullptr, "host byte write requires an output stream");
        return [stream](Word byte) -> Word {
            require(byte <= 255, "host byte write argument out of range");
            return std::fputc(static_cast<int>(byte), stream) != EOF;
        };
    case I::stdout_flush:
    case I::stderr_flush:
        require(stream != nullptr, "host flush requires an output stream");
        return [stream](Word) -> Word { return std::fflush(stream) == 0; };
    }
    throw Error("unknown host intrinsic");
}
} // namespace p8code
