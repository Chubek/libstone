#include "dombuild/fingerprint.h"
#include <fstream>
#include <sstream>
#include <iomanip>
#include <openssl/evp.h>
#include <cstring>
#include <string.h>

namespace dombuild {

std::string FingerprintEngine::hash_sha256(const std::string &data) const {
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int hash_len = 0;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) return "";
    if (EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr) != 1 ||
        EVP_DigestUpdate(ctx, data.data(), data.size()) != 1 ||
        EVP_DigestFinal_ex(ctx, hash, &hash_len) != 1) {
        EVP_MD_CTX_free(ctx);
        return "";
    }
    EVP_MD_CTX_free(ctx);

    std::ostringstream oss;
    for (unsigned int i = 0; i < hash_len; ++i) {
        oss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
    }
    return oss.str();
}

dombuild_fingerprint_t FingerprintEngine::compute(
    const BuildAction &action,
    const Toolchain &toolchain,
    const std::string &profile_name,
    const std::string &platform_id) const {

    std::ostringstream oss;
    oss << action.kind << "|";
    for (const auto &a : action.argv) oss << a << " ";
    oss << "|";
    for (const auto &in : action.inputs) oss << in << ",";
    oss << "|";
    for (const auto &tc : toolchain.entries) oss << tc.name << ":" << tc.version << ";";
    oss << "|" << profile_name;
    oss << "|" << platform_id;

    dombuild_fingerprint_t fp{};
    fp.hash = strdup(hash_sha256(oss.str()).c_str());

    std::ostringstream inputs_json;
    inputs_json << "[";
    for (size_t i = 0; i < action.inputs.size(); ++i) {
        if (i > 0) inputs_json << ",";
        inputs_json << "\"" << action.inputs[i] << "\"";
    }
    inputs_json << "]";
    fp.inputs_json = strdup(inputs_json.str().c_str());

    std::ostringstream tc_id;
    for (const auto &tc : toolchain.entries) {
        tc_id << tc.name << ":" << tc.version << ";";
    }
    fp.toolchain_id = strdup(tc_id.str().c_str());
    fp.profile_name = strdup(profile_name.c_str());
    fp.platform_id = strdup(platform_id.c_str());

    return fp;
}

dombuild_fingerprint_t FingerprintEngine::compute_for_target(
    const BuildTarget &target,
    const Toolchain &toolchain,
    const std::string &profile_name) const {

    dombuild_fingerprint_t fp{};
    std::ostringstream oss;
    oss << target.name << "|" << target.language;
    for (const auto &s : target.sources) oss << "|" << s;
    for (const auto &d : target.defines) oss << "|" << d;
    for (const auto &entry : toolchain.entries) oss << "|" << entry.path << ":" << entry.version;

    fp.hash = strdup(hash_sha256(oss.str()).c_str());
    fp.profile_name = strdup(profile_name.c_str());
    fp.platform_id = strdup("linux");

    return fp;
}

std::string FingerprintEngine::file_fingerprint(const std::string &path) const {
    std::ifstream file(path, std::ios::binary);
    if (!file) return "";

    std::ostringstream oss;
    oss << file.rdbuf();
    return hash_sha256(oss.str());
}

std::string FingerprintEngine::string_fingerprint(const std::string &data) const {
    return hash_sha256(data);
}

bool FingerprintEngine::verify(const dombuild_fingerprint_t &a,
                                const dombuild_fingerprint_t &b) const {
    return a.hash && b.hash && std::string(a.hash) == std::string(b.hash);
}

} // namespace dombuild
