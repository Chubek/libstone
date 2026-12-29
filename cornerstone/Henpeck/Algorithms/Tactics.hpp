#pragma once
#include "../Core/Session.hpp"
namespace henpeck::algorithms {
// Link Henpeck::algorithms for this compiled registry. It leaves the old
// tactic names untouched; caller can add all new named algorithms in one
// transaction. Structured checkers (Groebner, model checking etc.) are
// deliberately not disguised as single-judgment HOL tactics.
struct Family {
    const char* name;
    const char* header;
    const char* tactics;
    const char* evidence;
};
const std::vector<Family>& families();
void register_tactics(Session& session);
}
