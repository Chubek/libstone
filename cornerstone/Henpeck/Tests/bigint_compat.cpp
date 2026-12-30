#include <smtlib2/arithmetic.hpp>
#include <libproof/LibProof.hpp>
#include <type_traits>

static_assert(std::is_same_v<smtlib2::Integer, Firestone::proof::Integer>);
firestone::bignum::BigInt bigint_other();

int main() {
    const smtlib2::Integer first("123456789012345678901234567890");
    const auto value = firestone::bignum::lcm(first, bigint_other());
    return value == first * bigint_other() ? 0 : 1;
}
