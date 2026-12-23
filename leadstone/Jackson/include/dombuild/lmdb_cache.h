#ifndef DOMBUILD_LMDB_CACHE_H
#define DOMBUILD_LMDB_CACHE_H

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace dombuild {

/** Aggregate usage counters for the persistent cache. */
struct CacheStats {
    uint64_t actions = 0;       ///< entries in the "actions" domain
    uint64_t acquisitions = 0;  ///< entries in the "acquisitions" domain
    uint64_t hits = 0;          ///< successful lookups
    uint64_t misses = 0;        ///< failed lookups
    uint64_t stores = 0;        ///< committed writes
    uint64_t evictions = 0;     ///< entries dropped by gc()/clear()
    uint64_t bytes = 0;         ///< approximate value payload bytes
    uint64_t map_size = 0;      ///< current LMDB map size in bytes
};

class LMDBCacheImpl;

/** Persistent, crash-safe, transactional cache built on LMDB (vendored lmdbxx).
 *
 * Domains partition the keyspace:
 *   "actions"       fingerprint hash -> output digest record (build skipping)
 *   "acquisitions"  package identity  -> provenance record (pool metadata)
 *
 * Values are opaque strings; callers own their format. Records that embed a
 * "last_used:<epoch>" token participate in LRU/TTL eviction via gc().
 *
 * Concurrency: an internal mutex guards transactions, map resizing and close.
 * LMDB serializes writers across processes and provides crash consistency.
 *
 * The environment grows on demand: an MDB_MAP_FULL failure doubles the map
 * size and retries the write up to MAX_MAP_SIZE.
 */
class LMDBCache {
public:
    static constexpr uint64_t DEFAULT_MAP_SIZE = 1ull << 30;  // 1 GiB
    static constexpr uint64_t MAX_MAP_SIZE = 1ull << 40;      // 1 TiB

    explicit LMDBCache(std::string directory, uint64_t map_size = DEFAULT_MAP_SIZE);
    ~LMDBCache();
    LMDBCache(const LMDBCache &) = delete;
    LMDBCache &operator=(const LMDBCache &) = delete;

    /// Create the directory and open the environment. Reports why it failed.
    bool open(std::string &error);
    void close();
    bool is_open() const;
    const std::string &directory() const { return directory_; }

    /// Transactional key/value access within a domain.
    bool store(const std::string &domain, const std::string &key, const std::string &value);
    bool lookup(const std::string &domain, const std::string &key, std::string &value);
    bool contains(const std::string &domain, const std::string &key);
    bool remove(const std::string &domain, const std::string &key);

    /// Usage counters. lookup() itself is side-effect free; callers record
    /// hits/misses so read-only transactions stay cheap.
    void count_hit();
    void count_miss();
    void count_store();
    CacheStats stats();

    /// Evict entries older than max_age_seconds (by their embedded
    /// "last_used:<epoch>" token) and, when the domain still exceeds
    /// max_entries, the least-recently-used surplus. Returns evicted count.
    size_t gc(const std::string &domain, uint64_t max_entries, uint64_t max_age_seconds);

    /// Drop every domain and reset counters.
    bool clear();

    /// Enumerate a domain (optionally capped). Keys are returned in LMDB order.
    size_t list(const std::string &domain,
                std::vector<std::pair<std::string, std::string>> &entries,
                size_t limit = 0);

private:
    bool store_growing(const std::string &domain, const std::string &key, const std::string &value);
    void bump_counter(const char *name);

    std::string directory_;
    uint64_t map_size_;
    mutable std::mutex write_mutex_;
    std::unique_ptr<LMDBCacheImpl> impl_;
};

} // namespace dombuild

#endif // DOMBUILD_LMDB_CACHE_H
