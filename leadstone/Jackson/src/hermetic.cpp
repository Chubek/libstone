#include "dombuild/hermetic.h"
#include <cstdlib>
#include <algorithm>

namespace dombuild {

bool HermeticChecker::validate_environment(const StringMap &env) const {
    for (const auto &kv : env)
        if (kv.first.empty() || kv.first.find('=') != std::string::npos ||
            kv.first.find('\0') != std::string::npos || kv.second.find('\0') != std::string::npos) return false;
    return true;
}

bool HermeticChecker::validate_network(bool network_used) const {
    if (policy_.network == "disabled" && network_used) {
        return false;
    }
    return true;
}

bool HermeticChecker::validate_reads(const StringList &declared,
                                      const StringList &actual) const {
    if (policy_.undeclared_reads == "error") {
        for (const auto &a : actual) {
            if (std::find(declared.begin(), declared.end(), a) == declared.end()) {
                return false;
            }
        }
    }
    return true;
}

bool HermeticChecker::validate_writes(const StringList &declared,
                                       const StringList &actual) const {
    if (policy_.undeclared_writes == "error") {
        for (const auto &a : actual) {
            if (std::find(declared.begin(), declared.end(), a) == declared.end()) {
                return false;
            }
        }
    }
    return true;
}

bool HermeticChecker::validate_timestamps() const {
    if (policy_.timestamps == "normalized") {
        return true;
    }
    return true;
}

bool HermeticChecker::is_clean_environment() const {
    return policy_.environment == "clean";
}

StringMap HermeticChecker::build_clean_environment() const {
    StringMap env;
    const char *path = getenv("PATH");
    if (path) env["PATH"] = path;
    const char *home = getenv("HOME");
    if (home) env["HOME"] = home;
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir) env["TMPDIR"] = tmpdir;
    else env["TMPDIR"] = "/tmp";
    return env;
}

} // namespace dombuild
