#include <dynamo/payload_verification.hpp>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <vector>

#if defined(__x86_64__) && defined(__linux__)
#include <cstring>
#include <sys/mman.h>
#include <unistd.h>
#endif

using dynamo::payload_verification::Verdict;
using dynamo::payload_verification::verify_x86_64_sysv_u32;
using Bytes = std::vector<std::uint8_t>;

static void check(bool value, const char *message) {
    if (!value) throw std::runtime_error(message);
}

#if defined(__x86_64__) && defined(__linux__)
// Independent implementation check only; these samples are not the proof.
static std::uint32_t run(const Bytes &code, std::uint32_t x, std::uint32_t y) {
    const auto size = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
    void *p = mmap(nullptr, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    check(p != MAP_FAILED, "mmap failed");
    std::memcpy(p, code.data(), code.size());
    check(mprotect(p, size, PROT_READ | PROT_EXEC) == 0, "mprotect failed");
    using Fn = std::uint32_t (*)(std::uint32_t, std::uint32_t);
    auto fn = reinterpret_cast<Fn>(p);
    const auto value = fn(x, y);
    check(munmap(p, size) == 0, "munmap failed");
    return value;
}
#endif

int main() {
    try {
        const Bytes add_xy{0x89, 0xf8, 0x01, 0xf0, 0xc3};
        const Bytes add_yx{0x89, 0xf0, 0x01, 0xf8, 0xc3};
        const Bytes sub{0x89, 0xf8, 0x29, 0xf0, 0xc3};
        const Bytes x{0x89, 0xf8, 0xc3};
        const Bytes zero{0x31, 0xc0, 0xc3};
        const Bytes cancel{0x89, 0xf8, 0x29, 0xf8, 0xc3};
        check(verify_x86_64_sysv_u32(add_xy, add_yx).verdict == Verdict::proved,
              "commutative addition not proved");
        check(verify_x86_64_sysv_u32(zero, cancel).verdict == Verdict::proved,
              "cancellation not proved");
        check(verify_x86_64_sysv_u32(add_xy, sub).verdict == Verdict::disproved,
              "different implementation accepted");
        check(verify_x86_64_sysv_u32(x, zero).verdict == Verdict::disproved,
              "differing argument dependence accepted");

        // Same initial bytes/declaration cannot hide a changed operand or code.
        auto forged = add_xy;
        forged[3] = 0xf8;
        check(verify_x86_64_sysv_u32(add_xy, forged).verdict == Verdict::disproved,
              "changed actual instruction accepted");
        const std::vector<Bytes> bad{
            {}, {0xc3}, {0x01, 0xf0, 0xc3}, {0x89}, {0x89, 0xf8},
            {0x89, 0xf8, 0xc3, 0x90}, {0x89, 0xf8, 0xc3, 0xc3},
            {0x48, 0x89, 0xf8, 0xc3}, // 64-bit prefix changes semantics
            {0x89, 0xf8, 0xe8, 0, 0, 0, 0, 0xc3}, // call
            {0x89, 0xf8, 0xeb, 0xfe, 0xc3}, // loop
            {0x89, 0xf8, 0x89, 0x07, 0xc3}, // store
            {0x89, 0xf8, 0x8b, 0x07, 0xc3}, // load
            {0x89, 0xf8, 0xc2, 0, 0}, // nonstandard return
            {0x89, 0xf8, 0x0f, 0x05, 0xc3}, // syscall
            Bytes(130, 0x90)
        };
        for (const auto &payload : bad) {
            check(verify_x86_64_sysv_u32(payload, payload).verdict == Verdict::unknown,
                  "unsupported identical payload accepted");
            check(verify_x86_64_sysv_u32(x, payload).verdict == Verdict::unknown,
                  "unsupported target accepted");
            check(verify_x86_64_sysv_u32(payload, x).verdict == Verdict::unknown,
                  "unsupported source accepted");
        }
        // Exhaust every possible ModRM byte for all recognized opcodes.
        for (unsigned op : {0x89u, 0x31u, 0x01u, 0x29u}) {
            for (unsigned m = 0; m != 256; ++m) {
                Bytes p{0x89, 0xf8, static_cast<std::uint8_t>(op),
                        static_cast<std::uint8_t>(m), 0xc3};
                const bool allowed = (op == 0x31 && m == 0xc0) ||
                    ((op == 0x89 || op == 0x01 || op == 0x29) &&
                     (m == 0xf8 || m == 0xf0));
                check((verify_x86_64_sysv_u32(p, p).verdict == Verdict::proved) == allowed,
                      "ModRM whitelist failure");
            }
        }
        auto snapshot = verify_x86_64_sysv_u32(add_xy, add_yx);
        auto mutable_target = add_yx;
        snapshot = verify_x86_64_sysv_u32(add_xy, mutable_target);
        mutable_target[3] = 0xf0;
        check(snapshot.target == add_yx, "verified snapshot aliases caller memory");

#if defined(__x86_64__) && defined(__linux__)
        for (std::uint32_t a : {0u, 1u, 0x7fffffffu, 0x80000000u, 0xffffffffu}) {
            for (std::uint32_t b : {0u, 1u, 0x7fffffffu, 0x80000000u, 0xffffffffu}) {
                check(run(add_xy, a, b) == a + b, "native add mismatch");
                check(run(add_yx, a, b) == a + b, "native reversed add mismatch");
                check(run(sub, a, b) == a - b, "native subtract mismatch");
                check(run(cancel, a, b) == 0, "native cancellation mismatch");
            }
        }
#endif
        std::cout << "payload verification adversarial checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
