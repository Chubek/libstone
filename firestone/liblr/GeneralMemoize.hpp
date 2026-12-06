#pragma once

#include <cstddef>
#include <functional>
#include <iterator>
#include <list>
#include <memory>
#include <unordered_map>
#include <utility>

namespace firestone::lr {

// Keep a table per input, or include input identity and all result-affecting
// parser state in the key. Keys and values are stored by value; callers must
// keep any referenced data alive and keep keys' hash/equality stable.
//
// A null find result is a cache miss. An empty stored std::optional is a hit
// and can represent a parse failure. The table stores completed results only:
// callers handle recursive visits to the same key before it is remembered.
// Access is unsynchronized; keys, values and functors must not reenter the
// table from operations invoked by the table itself.
template <typename Key, typename Value, typename Hash = std::hash<Key>,
          typename KeyEqual = std::equal_to<Key>>
class MemoTable {
public:
    static constexpr std::size_t default_capacity = 1024;

    // At capacity, a new key evicts the oldest inserted key. Reads and updates
    // do not change insertion order. Capacity zero disables storage and lookup.
    // Equivalent keys must hash alike, as with std::unordered_map.
    explicit MemoTable(std::size_t capacity = default_capacity,
                       const Hash& hash = Hash{}, const KeyEqual& equal = KeyEqual{})
        : capacity_(capacity), hash_(hash), equal_(equal) {}

    // The index holds iterators into this table's entry list.
    MemoTable(const MemoTable&) = delete;
    MemoTable& operator=(const MemoTable&) = delete;

    std::size_t capacity() const noexcept { return capacity_; }
    std::size_t size() const noexcept { return entries_.size(); }

    void clear() noexcept {
        index_.clear();
        entries_.clear();
    }

    // The returned pointer remains valid until its entry is updated, evicted,
    // or cleared, or until this table is destroyed.
    const Value* find(const Key& key) const {
        if (entries_.empty()) return nullptr;
        const auto found = findEntry(index_, hash_(key), key);
        return found == index_.end() ? nullptr : std::addressof(found->second->value);
    }

    // Store or replace a completed result. If this throws, existing entries
    // and their insertion order are unchanged.
    void remember(Key key, Value value) {
        if (capacity_ == 0) return;
        const auto hash = hash_(key);
        const auto found = findEntry(index_, hash, key);
        if (found != index_.end()) {
            const auto previous = found->second;
            found->second = entries_.emplace(previous, hash, key, value);
            entries_.erase(previous);
            return;
        }

        entries_.emplace_back(hash, key, value);
        try {
            index_.emplace(hash, std::prev(entries_.end()));
        } catch (...) {
            entries_.pop_back();
            throw;
        }
        if (size() > capacity_) {
            // Find the FIFO victim by its cached hash and list position, so
            // eviction cannot call user code after committing the insertion.
            const auto bucket = index_.equal_range(entries_.front().hash);
            auto victim = bucket.first;
            while (victim->second != entries_.begin()) ++victim;
            index_.erase(victim);
            entries_.pop_front();
        }
    }

private:
    struct Entry {
        Entry(std::size_t hash, Key& key, Value& value)
            : hash(hash), key(std::move_if_noexcept(key)), value(std::move_if_noexcept(value)) {}

        std::size_t hash;
        Key key;
        Value value;
    };

    using Entries = std::list<Entry>;
    using Index = std::unordered_multimap<std::size_t, typename Entries::iterator>;

    template <typename EntryIndex>
    auto findEntry(EntryIndex& index, std::size_t hash, const Key& key) const {
        const auto bucket = index.equal_range(hash);
        for (auto entry = bucket.first; entry != bucket.second; ++entry)
            if (equal_(key, std::as_const(entry->second->key))) return entry;
        return index.end();
    }

    std::size_t capacity_;
    Hash hash_;
    KeyEqual equal_;
    Entries entries_;
    Index index_;
};

} // namespace firestone::lr
