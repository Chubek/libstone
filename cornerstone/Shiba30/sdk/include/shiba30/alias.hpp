#pragma once
#include <shiba30/points_to.hpp>
namespace shiba30 {
enum class alias_result { no, may, must };
inline alias_result alias(const points_to &facts, sh_id a, sh_id b) {
    if (facts.incomplete(a) || facts.incomplete(b))
        return alias_result::may;
    auto &x = facts.objects(a);
    auto &y = facts.objects(b);
    for (auto o : x)
        if (y.contains(o))
            return x.size() == 1 && y.size() == 1 ? alias_result::must : alias_result::may;
    return alias_result::no;
}
} // namespace shiba30
