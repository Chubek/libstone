#include "dombuild/cache.h"
#include <sys/stat.h>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <openssl/evp.h>
#include <vector>
#include <unistd.h>
#include <filesystem>
#include "dombuild/fingerprint.h"

namespace dombuild {

namespace {

uint64_t now_epoch() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

/// LMDB record layout ("actions" domain), one entry per fingerprint hash:
///
///   DOMBUILD-CACHE-3 <hash>
///   created:<epoch> last_used:<epoch> hits:<n>
///   "<output-path>" <digest>
///   ...
///
/// The metadata line doubles as the LRU/TTL token consumed by LMDBCache::gc.
std::string format_record(const std::string &hash,
                          uint64_t created, uint64_t last_used, uint64_t hits,
                          const std::vector<std::pair<std::string, std::string>> &outputs) {
    std::ostringstream out;
    out << "DOMBUILD-CACHE-3 " << hash << "\n"
        << "created:" << created << " last_used:" << last_used << " hits:" << hits << "\n";
    for (const auto &entry : outputs) {
        out << std::quoted(entry.first) << ' ' << entry.second << "\n";
    }
    return out.str();
}

bool parse_record(const std::string &record, const std::string &hash,
                  uint64_t &created, uint64_t &last_used, uint64_t &hits,
                  std::vector<std::pair<std::string, std::string>> &outputs) {
    std::istringstream in(record);
    std::string line;
    if (!std::getline(in, line) || line != "DOMBUILD-CACHE-3 " + hash) return false;
    if (!std::getline(in, line)) return false;
    std::istringstream meta(line);
    std::string token;
    created = last_used = hits = 0;
    while (meta >> token) {
        auto value = token.find(':');
        if (value == std::string::npos) continue;
        const auto number = std::strtoull(token.c_str() + value + 1, nullptr, 10);
        if (token.rfind("created:", 0) == 0) created = number;
        else if (token.rfind("last_used:", 0) == 0) last_used = number;
        else if (token.rfind("hits:", 0) == 0) hits = number;
    }
    outputs.clear();
    std::string output, digest;
    while (in >> std::quoted(output) >> digest) {
        outputs.emplace_back(output, digest);
    }
    return !outputs.empty() && in.eof();
}

/// Verify every recorded output still exists with its recorded digest.
bool outputs_intact(const std::vector<std::pair<std::string, std::string>> &outputs) {
    FingerprintEngine engine;
    for (const auto &entry : outputs) {
        if (engine.file_fingerprint(entry.first) != entry.second) return false;
    }
    return true;
}

} // namespace

Cache::Cache(const std::string &cache_dir) : cache_dir_(cache_dir) {
    std::error_code ec;
    std::filesystem::create_directories(cache_dir_, ec);
    lmdb_ = std::make_unique<LMDBCache>((std::filesystem::path(cache_dir_) / "lmdb").string());
    std::string error;
    if (!lmdb_->open(error)) {
        // Fall back to the flat-file layout; the cache is an optimization.
        lmdb_.reset();
    }
}

Cache::~Cache() = default;

bool Cache::lmdb_active() const { return lmdb_ && lmdb_->is_open(); }

std::string Cache::compute_hash(const dombuild_fingerprint_t &fp) const {
    std::string data;
    if (fp.hash) data += fp.hash;
    if (fp.inputs_json) data += fp.inputs_json;
    if (fp.toolchain_id) data += fp.toolchain_id;
    if (fp.profile_name) data += fp.profile_name;
    if (fp.platform_id) data += fp.platform_id;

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

std::string Cache::entry_path(const std::string &hash) const {
    return cache_dir_ + "/" + hash;
}

bool Cache::lookup_flat(const std::string &hash, bool &out_found) {
    out_found = false;
    const std::string path = entry_path(hash);
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return true;

    std::ifstream in(path);
    if (!in) return true;

    std::string line;
    std::getline(in, line);
    if (line != "DOMBUILD-CACHE-2 " + hash) return true;
    std::vector<std::pair<std::string, std::string>> outputs;
    std::string output, digest;
    while (in >> std::quoted(output) >> digest) {
        outputs.emplace_back(output, digest);
    }
    out_found = !outputs.empty() && in.eof() && outputs_intact(outputs);
    if (out_found && lmdb_active()) {
        // Migrate the legacy entry into the LMDB index, then drop the file.
        migrate_flat(hash);
    }
    return true;
}

bool Cache::migrate_flat(const std::string &hash) {
    // Re-read the flat entry to capture its full output set.
    std::ifstream in(entry_path(hash));
    if (!in) return false;
    std::string line;
    std::getline(in, line);
    std::vector<std::pair<std::string, std::string>> outputs;
    std::string output, digest;
    while (in >> std::quoted(output) >> digest) {
        outputs.emplace_back(output, digest);
    }
    if (outputs.empty()) return false;
    const auto now = now_epoch();
    const auto record = format_record(hash, now, now, 0, outputs);
    if (!lmdb_->store("actions", hash, record)) return false;
    unlink(entry_path(hash).c_str());
    return true;
}

bool Cache::lookup(const dombuild_fingerprint_t &fp, bool &out_found) {
    if (!enabled_) { out_found = false; return true; }

    const std::string hash = compute_hash(fp);
    if (hash.empty()) { out_found = false; return true; }

    if (lmdb_active()) {
        std::string record;
        if (lmdb_->lookup("actions", hash, record)) {
            uint64_t created = 0, last_used = 0, hits = 0;
            std::vector<std::pair<std::string, std::string>> outputs;
            if (parse_record(record, hash, created, last_used, hits, outputs) &&
                outputs_intact(outputs)) {
                const auto now = now_epoch();
                lmdb_->store("actions", hash,
                             format_record(hash, created ? created : now, now, hits + 1, outputs));
                lmdb_->count_hit();
                out_found = true;
                return true;
            }
            // Record is stale (outputs pruned or tampered): drop it.
            lmdb_->remove("actions", hash);
        }
        lmdb_->count_miss();
        // Legacy flat entries predate the LMDB index; migrate on first hit.
        bool flat_found = false;
        if (!lookup_flat(hash, flat_found)) return false;
        out_found = flat_found;
        return true;
    }
    return lookup_flat(hash, out_found);
}

bool Cache::store(const dombuild_fingerprint_t &fp,
                   const std::vector<std::string> &output_paths) {
    if (!enabled_ || output_paths.empty()) return true;

    const std::string hash = compute_hash(fp);
    if (hash.empty()) return true;

    FingerprintEngine engine;
    std::vector<std::pair<std::string, std::string>> outputs;
    outputs.reserve(output_paths.size());
    for (const auto &op : output_paths) {
        auto digest = engine.file_fingerprint(op);
        if (digest.empty()) return false;
        outputs.emplace_back(op, digest);
    }

    if (lmdb_active()) {
        const auto now = now_epoch();
        // Preserve created/hits across re-stores of the same fingerprint.
        uint64_t created = now, last_used = 0, hits = 0;
        std::string previous;
        std::vector<std::pair<std::string, std::string>> ignored;
        if (lmdb_->lookup("actions", hash, previous)) {
            parse_record(previous, hash, created, last_used, hits, ignored);
        }
        return lmdb_->store("actions", hash, format_record(hash, created, now, hits, outputs));
    }

    const std::string path = entry_path(hash);
    std::string temporary = path + ".XXXXXX";
    int fd = mkstemp(temporary.data());
    if (fd < 0) return false;
    close(fd);
    /* mkstemp mutated `temporary` in place; keep the template alive and
     * verify the name still resides in the cache directory. */
    if (temporary.compare(0, cache_dir_.size(), cache_dir_)) return false;
    std::ofstream out(temporary);
    if (!out) return false;

    out << "DOMBUILD-CACHE-2 " << hash << "\n";
    for (const auto &entry : outputs) {
        out << std::quoted(entry.first) << ' ' << entry.second << "\n";
    }
    out.close();
    if (!out || rename(temporary.c_str(), path.c_str())) { unlink(temporary.c_str()); return false; }
    return true;
}

bool Cache::invalidate(const dombuild_fingerprint_t &fp) {
    if (!enabled_) return true;

    const std::string hash = compute_hash(fp);
    if (lmdb_active()) lmdb_->remove("actions", hash);
    unlink(entry_path(hash).c_str());
    return true;
}

CacheStats Cache::stats() {
    return lmdb_active() ? lmdb_->stats() : CacheStats{};
}

bool Cache::clear() {
    if (lmdb_active() && !lmdb_->clear()) return false;
    // Remove legacy flat entries alongside the LMDB domains.
    std::error_code ec;
    for (auto &entry : std::filesystem::directory_iterator(cache_dir_, ec)) {
        if (entry.is_regular_file() && entry.path().filename().string().size() == 64) {
            std::filesystem::remove(entry.path(), ec);
        }
    }
    return true;
}

size_t Cache::gc(uint64_t max_entries, uint64_t max_age_seconds) {
    return lmdb_active() ? lmdb_->gc("actions", max_entries, max_age_seconds) : 0;
}

} // namespace dombuild
