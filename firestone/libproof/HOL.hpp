#pragma once
#include "Binder.hpp"
#include "Kernel.hpp"
namespace Firestone::proof {
inline Term apply(Term function,Term argument){return binary(Op::Apply,std::move(function),std::move(argument));}
inline Term iff(Term p,Term q){require(p.type()==Type::boolean()&&q.type()==Type::boolean(),"iff expects propositions");return equal(std::move(p),std::move(q));}
inline Term integer(std::int64_t n){return Term::number(Integer(n));}
inline Term natural(std::uint64_t n){return Term::number(Integer(std::to_string(n)),Type::natural());}
inline Term bits(std::uint64_t n,std::size_t width){return Term::number(Integer(std::to_string(n)),Type::bits(width));}
}
