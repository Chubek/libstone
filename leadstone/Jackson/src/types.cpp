#include "dombuild/types.h"
#include <sstream>
#include <iomanip>
#include <openssl/evp.h>
#include <algorithm>

namespace dombuild {

static std::string sha256(const std::string &data) {
    unsigned char hash[EVP_MAX_MD_SIZE];
    unsigned int hash_len = 0;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    EVP_DigestInit_ex(ctx, EVP_sha256(), nullptr);
    EVP_DigestUpdate(ctx, data.data(), data.size());
    EVP_DigestFinal_ex(ctx, hash, &hash_len);
    EVP_MD_CTX_free(ctx);

    std::ostringstream oss;
    for (unsigned int i = 0; i < hash_len; ++i) {
        oss << std::hex << std::setw(2) << std::setfill('0') << (int)hash[i];
    }
    return oss.str();
}

std::string BuildAction::fingerprint() const {
    std::ostringstream oss;
    auto field = [&](const std::string &v) { oss << v.size() << ':' << v; };
    field(kind);
    for (const auto &a : argv) field(a);
    field(cwd.empty() ? "." : cwd);
    field(depfile);
    for (const auto &in : inputs) field(in);
    for (const auto &out : outputs) field(out);
    std::vector<std::pair<std::string, std::string>> sorted(env.begin(), env.end());
    std::sort(sorted.begin(), sorted.end());
    for (const auto &kv : sorted) { field(kv.first); field(kv.second); }
    oss << timeout;
    return sha256(oss.str());
}

} // namespace dombuild
