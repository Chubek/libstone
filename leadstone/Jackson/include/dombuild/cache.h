#ifndef DOMBUILD_CACHE_H
#define DOMBUILD_CACHE_H

#include "dombuild.h"
#include "dombuild/lmdb_cache.h"
#include <string>
#include <memory>
#include <vector>

namespace dombuild {

/** Action-result cache.
 *
 * Primary index: an LMDB environment under <cache_dir>/lmdb (vendored lmdbxx),
 * giving transactional durability, hit/miss statistics and LRU/TTL eviction.
 * When LMDB is unavailable (not compiled in, cannot open), the historical
 * flat-file layout (<cache_dir>/<hash>) is used unchanged, and any legacy
 * flat entry encountered by lookup() is migrated into LMDB on the fly.
 *
 * A cache hit still re-verifies the recorded output digests on disk, so a
 * pruned build tree never replays stale results.
 */
class Cache {
public:
    explicit Cache(const std::string &cache_dir);
    ~Cache();

    bool lookup(const dombuild_fingerprint_t &fp, bool &out_found);
    bool store(const dombuild_fingerprint_t &fp,
               const std::vector<std::string> &output_paths);
    bool invalidate(const dombuild_fingerprint_t &fp);

    void set_enabled(bool enabled) { enabled_ = enabled; }
    bool is_enabled() const { return enabled_; }

    const std::string &cache_dir() const { return cache_dir_; }

    /// True when the LMDB index is active (otherwise flat-file fallback).
    bool lmdb_active() const;
    /// Aggregate usage statistics (zeros when LMDB is inactive).
    CacheStats stats();
    /// Drop every cached entry and reset counters.
    bool clear();
    /// Evict by age (seconds since last use) and LRU surplus. Returns evicted count.
    size_t gc(uint64_t max_entries, uint64_t max_age_seconds);

private:
    std::string cache_dir_;
    bool enabled_ = true;
    std::unique_ptr<LMDBCache> lmdb_;

    std::string entry_path(const std::string &hash) const;
    std::string compute_hash(const dombuild_fingerprint_t &fp) const;
    bool lookup_flat(const std::string &hash, bool &out_found);
    bool migrate_flat(const std::string &hash);
};

} // namespace dombuild

#endif // DOMBUILD_CACHE_H
