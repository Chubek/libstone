#include "dombuild/lmdb_cache.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>
#include <unordered_set>

#ifdef DOMBUILD_HAVE_LMDB
#include <lmdb++.h>
#endif

namespace dombuild {

#ifdef DOMBUILD_HAVE_LMDB

namespace {

constexpr const char *DOMAINS[] = {"actions", "acquisitions"};
constexpr const char *COUNTER_DBI = "counters";
constexpr const char *META_DBI = "meta";
constexpr const char *SCHEMA_KEY = "schema";
constexpr const char *SCHEMA_VALUE = "dombuild-lmdb-cache/1";

uint64_t now_epoch() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

/// Extract the "last_used:<epoch>" token embedded in a record, or 0.
uint64_t record_last_used(const std::string &value) {
    const std::string token = "last_used:";
    auto position = value.find(token);
    if (position == std::string::npos) return 0;
    position += token.size();
    auto end = value.find_first_of(" \n\t", position);
    return std::strtoull(value.substr(position, end - position).c_str(), nullptr, 10);
}

bool known_domain(const std::string &domain) {
    return std::any_of(std::begin(DOMAINS), std::end(DOMAINS),
                       [&](const char *known) { return domain == known; });
}

} // namespace

class LMDBCacheImpl {
public:
    lmdb::env env{lmdb::env::create()};
    bool opened = false;

    ~LMDBCacheImpl() {
        if (opened) env.close();
    }

    lmdb::dbi domain_dbi(lmdb::txn &txn, const std::string &domain) {
        return lmdb::dbi::open(txn.handle(), domain.c_str(), MDB_CREATE);
    }

    uint64_t counter(lmdb::txn &txn, const char *name) {
        try {
            // Read-only transactions cannot create named DBs; a missing
            // counter database simply means every counter is still zero.
            auto dbi = lmdb::dbi::open(txn.handle(), COUNTER_DBI, 0);
            lmdb::val value{};
            if (!dbi.get(txn.handle(), lmdb::val{name, std::strlen(name)}, value)) return 0;
            return std::strtoull(std::string(value.data(), value.size()).c_str(), nullptr, 10);
        } catch (const lmdb::error &) {
            return 0;
        }
    }

    void set_counter(lmdb::txn &txn, const char *name, uint64_t value) {
        auto dbi = lmdb::dbi::open(txn.handle(), COUNTER_DBI, MDB_CREATE);
        auto text = std::to_string(value);
        lmdb::val key{name, std::strlen(name)};
        lmdb::val data{text.data(), text.size()};
        dbi.put(txn.handle(), key, data);
    }
};

bool LMDBCache::open(std::string &error) {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (impl_ && impl_->opened) return true;
    try {
        std::error_code ec;
        std::filesystem::create_directories(directory_, ec);
        if (ec) {
            error = "cannot create cache directory " + directory_ + ": " + ec.message();
            return false;
        }
        impl_ = std::make_unique<LMDBCacheImpl>();
        impl_->env.set_mapsize(map_size_);
        // actions, acquisitions, counters, meta + headroom for user domains
        impl_->env.set_max_dbs(8);
        impl_->env.open(directory_.c_str(), 0, 0664);
        {
            auto txn = lmdb::txn::begin(impl_->env.handle());
            auto meta = lmdb::dbi::open(txn.handle(), META_DBI, MDB_CREATE);
            lmdb::val previous{};
            if (meta.get(txn.handle(), lmdb::val{SCHEMA_KEY, std::strlen(SCHEMA_KEY)}, previous) &&
                std::string(previous.data(), previous.size()) != SCHEMA_VALUE) {
                error = "unsupported DOMBuild cache schema";
                txn.abort();
                impl_.reset();
                return false;
            }
            lmdb::val schema{SCHEMA_VALUE, std::strlen(SCHEMA_VALUE)};
            meta.put(txn.handle(), lmdb::val{SCHEMA_KEY, std::strlen(SCHEMA_KEY)}, schema);
            for (const char *domain : DOMAINS) {
                lmdb::dbi::open(txn.handle(), domain, MDB_CREATE);
            }
            lmdb::dbi::open(txn.handle(), COUNTER_DBI, MDB_CREATE);
            txn.commit();
        }
        impl_->opened = true;
        return true;
    } catch (const lmdb::error &e) {
        error = e.what();
        impl_.reset();
        return false;
    } catch (const std::exception &e) {
        error = e.what();
        impl_.reset();
        return false;
    }
}

void LMDBCache::close() {
    std::lock_guard<std::mutex> guard(write_mutex_);
    impl_.reset();
}

bool LMDBCache::is_open() const {
    std::lock_guard<std::mutex> guard(write_mutex_);
    return impl_ && impl_->opened;
}

bool LMDBCache::store(const std::string &domain, const std::string &key, const std::string &value) {
    if (!known_domain(domain)) return false;
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened) return false;
    try {
        return store_growing(domain, key, value);
    } catch (const lmdb::error &e) {
        (void)e;
        return false;
    }
}

bool LMDBCache::store_growing(const std::string &domain, const std::string &key, const std::string &value) {
    // Caller holds write_mutex_. On MDB_MAP_FULL, double the map and retry once.
    while (true) {
        try {
            auto txn = lmdb::txn::begin(impl_->env.handle());
            auto dbi = impl_->domain_dbi(txn, domain);
            lmdb::val k{key.data(), key.size()};
            lmdb::val v{value.data(), value.size()};
            dbi.put(txn.handle(), k, v);
            impl_->set_counter(txn, "stores", impl_->counter(txn, "stores") + 1);
            txn.commit();
            return true;
        } catch (const lmdb::map_full_error &) {
            if (map_size_ >= MAX_MAP_SIZE) return false;
            map_size_ = std::min(map_size_ * 2, MAX_MAP_SIZE);
            impl_->env.set_mapsize(map_size_);
        }
    }
    return false;
}

bool LMDBCache::lookup(const std::string &domain, const std::string &key, std::string &value) {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened || !known_domain(domain)) return false;
    try {
        auto txn = lmdb::txn::begin(impl_->env.handle(), nullptr, MDB_RDONLY);
        auto dbi = lmdb::dbi::open(txn.handle(), domain.c_str(), 0);
        lmdb::val data{};
        const bool found = dbi.get(txn.handle(), lmdb::val{key.data(), key.size()}, data);
        if (found) value.assign(data.data(), data.size());
        txn.abort();
        return found;
    } catch (const lmdb::error &) {
        return false;
    }
}

bool LMDBCache::contains(const std::string &domain, const std::string &key) {
    std::string unused;
    return lookup(domain, key, unused);
}

bool LMDBCache::remove(const std::string &domain, const std::string &key) {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened || !known_domain(domain)) return false;
    try {
        auto txn = lmdb::txn::begin(impl_->env.handle());
        auto dbi = impl_->domain_dbi(txn, domain);
        const bool removed = dbi.del(txn.handle(), lmdb::val{key.data(), key.size()});
        txn.commit();
        return removed;
    } catch (const lmdb::error &) {
        return false;
    }
}

void LMDBCache::bump_counter(const char *name) {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened) return;
    try {
        auto txn = lmdb::txn::begin(impl_->env.handle());
        impl_->set_counter(txn, name, impl_->counter(txn, name) + 1);
        txn.commit();
    } catch (const lmdb::error &) {
        // Counters are best-effort; never fail a build over statistics.
    }
}

void LMDBCache::count_hit() { bump_counter("hits"); }
void LMDBCache::count_miss() { bump_counter("misses"); }
void LMDBCache::count_store() { bump_counter("stores"); }

CacheStats LMDBCache::stats() {
    CacheStats stats;
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened) return stats;
    stats.map_size = map_size_;
    try {
        auto txn = lmdb::txn::begin(impl_->env.handle(), nullptr, MDB_RDONLY);
        for (const char *domain : DOMAINS) {
            auto dbi = lmdb::dbi::open(txn.handle(), domain, 0);
            auto cursor = lmdb::cursor::open(txn.handle(), dbi.handle());
            lmdb::val key{}, value{};
            uint64_t entries = 0;
            for (bool ok = cursor.get(key, value, MDB_FIRST); ok; ok = cursor.get(key, value, MDB_NEXT)) {
                ++entries;
                stats.bytes += value.size();
            }
            if (std::string(domain) == "actions") stats.actions = entries;
            else stats.acquisitions = entries;
        }
        stats.hits = impl_->counter(txn, "hits");
        stats.misses = impl_->counter(txn, "misses");
        stats.stores = impl_->counter(txn, "stores");
        stats.evictions = impl_->counter(txn, "evictions");
        txn.abort();
    } catch (const lmdb::error &) {
    }
    return stats;
}

size_t LMDBCache::gc(const std::string &domain, uint64_t max_entries, uint64_t max_age_seconds) {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened || !known_domain(domain)) return 0;
    try {
        // Rank and delete in one write transaction, so other processes cannot
        // refresh a victim between selection and deletion.
        auto txn = lmdb::txn::begin(impl_->env.handle());
        auto dbi = impl_->domain_dbi(txn, domain);
        std::vector<std::pair<uint64_t, std::string>> ranked;
        {
            auto cursor = lmdb::cursor::open(txn.handle(), dbi.handle());
            lmdb::val key{}, value{};
            for (bool ok = cursor.get(key, value, MDB_FIRST); ok; ok = cursor.get(key, value, MDB_NEXT)) {
                ranked.emplace_back(record_last_used(std::string(value.data(), value.size())),
                                    std::string(key.data(), key.size()));
            }
            cursor.close();
        }
        const uint64_t now = now_epoch();
        const uint64_t cutoff = max_age_seconds ? now - std::min(max_age_seconds, now) : 0;
        std::vector<std::string> victims;
        for (const auto &entry : ranked) {
            if (max_age_seconds && entry.first && entry.first < cutoff) {
                victims.push_back(entry.second);
            }
        }
        if (ranked.size() - victims.size() > max_entries) {
            // LRU surplus: oldest last_used first (missing stamps rank oldest).
            const std::unordered_set<std::string> expired(victims.begin(), victims.end());
            std::vector<std::pair<uint64_t, std::string>> survivors;
            for (const auto &entry : ranked) {
                if (!expired.count(entry.second)) {
                    survivors.push_back(entry);
                }
            }
            std::sort(survivors.begin(), survivors.end(),
                      [](const auto &a, const auto &b) { return a.first < b.first; });
            for (size_t i = 0; survivors.size() - i > max_entries; ++i) {
                victims.push_back(survivors[i].second);
            }
        }
        if (victims.empty()) return 0;
        for (const auto &key : victims) {
            dbi.del(txn.handle(), lmdb::val{key.data(), key.size()});
        }
        impl_->set_counter(txn, "evictions",
                           impl_->counter(txn, "evictions") + victims.size());
        txn.commit();
        return victims.size();
    } catch (const lmdb::error &) {
        return 0;
    }
}

bool LMDBCache::clear() {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened) return false;
    try {
        auto txn = lmdb::txn::begin(impl_->env.handle());
        for (const char *domain : DOMAINS) {
            auto dbi = lmdb::dbi::open(txn.handle(), domain, MDB_CREATE);
            dbi.drop(txn.handle(), false);
        }
        auto counters = lmdb::dbi::open(txn.handle(), COUNTER_DBI, MDB_CREATE);
        counters.drop(txn.handle(), false);
        impl_->set_counter(txn, "evictions", 0);
        txn.commit();
        return true;
    } catch (const lmdb::error &) {
        return false;
    }
}

size_t LMDBCache::list(const std::string &domain,
                       std::vector<std::pair<std::string, std::string>> &entries,
                       size_t limit) {
    std::lock_guard<std::mutex> guard(write_mutex_);
    if (!impl_ || !impl_->opened || !known_domain(domain)) return 0;
    try {
        auto txn = lmdb::txn::begin(impl_->env.handle(), nullptr, MDB_RDONLY);
        auto dbi = lmdb::dbi::open(txn.handle(), domain.c_str(), 0);
        auto cursor = lmdb::cursor::open(txn.handle(), dbi.handle());
        std::string key, value;
        for (bool ok = cursor.get(key, value, MDB_FIRST); ok; ok = cursor.get(key, value, MDB_NEXT)) {
            entries.emplace_back(key, value);
            if (limit && entries.size() >= limit) break;
        }
        cursor.close();
        txn.abort();
    } catch (const lmdb::error &) {
    }
    return entries.size();
}

#else // !DOMBUILD_HAVE_LMDB — flat-file fallback only; LMDB layer is inert.

class LMDBCacheImpl {};

bool LMDBCache::open(std::string &error) { error = "LMDB support not compiled in"; return false; }
void LMDBCache::close() {}
bool LMDBCache::is_open() const { return false; }
bool LMDBCache::store(const std::string &, const std::string &, const std::string &) { return false; }
bool LMDBCache::store_growing(const std::string &, const std::string &, const std::string &) { return false; }
bool LMDBCache::lookup(const std::string &, const std::string &, std::string &) { return false; }
bool LMDBCache::contains(const std::string &, const std::string &) { return false; }
bool LMDBCache::remove(const std::string &, const std::string &) { return false; }
void LMDBCache::bump_counter(const char *) {}
void LMDBCache::count_hit() {}
void LMDBCache::count_miss() {}
void LMDBCache::count_store() {}
CacheStats LMDBCache::stats() { return {}; }
size_t LMDBCache::gc(const std::string &, uint64_t, uint64_t) { return 0; }
bool LMDBCache::clear() { return true; }
size_t LMDBCache::list(const std::string &, std::vector<std::pair<std::string, std::string>> &, size_t) { return 0; }

#endif // DOMBUILD_HAVE_LMDB

LMDBCache::LMDBCache(std::string directory, uint64_t map_size)
    : directory_(std::move(directory)), map_size_(map_size), impl_(nullptr) {}

LMDBCache::~LMDBCache() = default;

} // namespace dombuild
