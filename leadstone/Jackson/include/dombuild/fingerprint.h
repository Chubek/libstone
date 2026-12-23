#ifndef DOMBUILD_FINGERPRINT_H
#define DOMBUILD_FINGERPRINT_H

#include "dombuild.h"
#include "dombuild/types.h"
#include <string>

namespace dombuild {

class FingerprintEngine {
public:
    FingerprintEngine() = default;

    dombuild_fingerprint_t compute(const BuildAction &action,
                                    const Toolchain &toolchain,
                                    const std::string &profile_name,
                                    const std::string &platform_id) const;

    dombuild_fingerprint_t compute_for_target(const BuildTarget &target,
                                               const Toolchain &toolchain,
                                               const std::string &profile_name) const;

    std::string file_fingerprint(const std::string &path) const;
    std::string string_fingerprint(const std::string &data) const;
    bool verify(const dombuild_fingerprint_t &a, const dombuild_fingerprint_t &b) const;

private:
    std::string hash_sha256(const std::string &data) const;
};

} // namespace dombuild

#endif // DOMBUILD_FINGERPRINT_H
