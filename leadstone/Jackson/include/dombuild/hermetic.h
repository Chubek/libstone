#ifndef DOMBUILD_HERMETIC_H
#define DOMBUILD_HERMETIC_H

#include "dombuild/types.h"
#include <string>

namespace dombuild {

class HermeticChecker {
public:
    HermeticChecker() = default;

    void set_policy(const HermeticPolicy &policy) { policy_ = policy; }
    const HermeticPolicy &policy() const { return policy_; }

    bool validate_environment(const StringMap &env) const;
    bool validate_network(bool network_used) const;
    bool validate_reads(const StringList &declared, const StringList &actual) const;
    bool validate_writes(const StringList &declared, const StringList &actual) const;
    bool validate_timestamps() const;

    bool is_clean_environment() const;
    StringMap build_clean_environment() const;

private:
    HermeticPolicy policy_;
};

} // namespace dombuild

#endif // DOMBUILD_HERMETIC_H
