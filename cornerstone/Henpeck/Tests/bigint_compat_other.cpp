#include <libproof/LibProof.hpp>
#include <smtlib2/arithmetic.hpp>
#include <type_traits>

static_assert(std::is_same_v<smtlib2::Integer, Firestone::proof::Integer>);
firestone::bignum::BigInt bigint_other() { return smtlib2::Integer(11); }
