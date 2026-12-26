#pragma once
#include "Context.hpp"
namespace Firestone::proof {
struct Judgment {
    Context assumptions;
    Term conclusion;
    friend bool operator==(const Judgment& a, const Judgment& b) {
        return a.assumptions == b.assumptions && a.conclusion == b.conclusion;
    }
    friend bool operator!=(const Judgment& a, const Judgment& b) { return !(a == b); }
};
}
