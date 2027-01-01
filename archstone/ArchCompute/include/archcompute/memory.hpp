#pragma once

// Host-only owned memory. This interface does not imply device accessibility,
// pinning, coherence, or support for asynchronous transfers.
#include "compute.hpp"
#include <limits>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace archcompute {
namespace memory_detail {
struct DomainState {
    explicit DomainState(std::size_t limit) : limit(limit) {}
    std::mutex mutex;
    std::size_t limit, used{};
};
struct Reservation {
    explicit Reservation(std::shared_ptr<DomainState> s) : state(std::move(s)) {}
    ~Reservation() {
        std::lock_guard lock(state->mutex);
        state->used -= bytes;
    }
    std::shared_ptr<DomainState> state;
    std::size_t bytes{};
};
struct BufferState {
    BufferState(std::shared_ptr<Reservation> r, std::size_t count)
        : reservation(std::move(r)), words(count) {}
    std::shared_ptr<Reservation> reservation;
    Words words;
    std::mutex mutex;
    std::size_t readers{};
    bool writer{};
};
}

// A lease keeps the allocation and its budget reservation alive even if the
// buffer and domain handles are destroyed. Concurrent readers are allowed;
// a writer is exclusive. Conflicting maps fail rather than block. Spans
// returned by words() must not be used after their lease ends.
class HostReadLease {
    std::shared_ptr<memory_detail::BufferState> state_;
    explicit HostReadLease(std::shared_ptr<memory_detail::BufferState> s)
        : state_(std::move(s)) {}
    friend class HostBuffer;
    void reset() noexcept {
        if (state_) {
            { std::lock_guard lock(state_->mutex); --state_->readers; }
            state_.reset();
        }
    }
public:
    HostReadLease(const HostReadLease&) = delete;
    HostReadLease& operator=(const HostReadLease&) = delete;
    HostReadLease(HostReadLease&& other) noexcept : state_(std::move(other.state_)) {}
    HostReadLease& operator=(HostReadLease&& other) noexcept {
        if (this != &other) { reset(); state_ = std::move(other.state_); }
        return *this;
    }
    ~HostReadLease() { reset(); }
    std::span<const Word> words() const noexcept {
        return state_ ? std::span<const Word>(state_->words) : std::span<const Word>{};
    }
};

class HostWriteLease {
    std::shared_ptr<memory_detail::BufferState> state_;
    explicit HostWriteLease(std::shared_ptr<memory_detail::BufferState> s)
        : state_(std::move(s)) {}
    friend class HostBuffer;
    void reset() noexcept {
        if (state_) {
            { std::lock_guard lock(state_->mutex); state_->writer = false; }
            state_.reset();
        }
    }
public:
    HostWriteLease(const HostWriteLease&) = delete;
    HostWriteLease& operator=(const HostWriteLease&) = delete;
    HostWriteLease(HostWriteLease&& other) noexcept : state_(std::move(other.state_)) {}
    HostWriteLease& operator=(HostWriteLease&& other) noexcept {
        if (this != &other) { reset(); state_ = std::move(other.state_); }
        return *this;
    }
    ~HostWriteLease() { reset(); }
    std::span<Word> words() const noexcept {
        return state_ ? std::span<Word>(state_->words) : std::span<Word>{};
    }
};

class HostDomain;
class HostBuffer {
    std::shared_ptr<memory_detail::BufferState> state_;
    explicit HostBuffer(std::shared_ptr<memory_detail::BufferState> s)
        : state_(std::move(s)) {}
    friend class HostDomain;
public:
    std::size_t size() const noexcept { return state_ ? state_->words.size() : 0; }
    HostReadLease map_read() const {
        if (!state_) throw std::logic_error("mapping a moved-from buffer");
        std::lock_guard lock(state_->mutex);
        if (state_->writer) throw std::logic_error("buffer has a write lease");
        ++state_->readers;
        return HostReadLease(state_);
    }
    HostWriteLease map_write() const {
        if (!state_) throw std::logic_error("mapping a moved-from buffer");
        std::lock_guard lock(state_->mutex);
        if (state_->writer || state_->readers) throw std::logic_error("buffer is mapped");
        state_->writer = true;
        return HostWriteLease(state_);
    }
};

// The budget counts requested Word storage, not allocator overhead or other
// runtime allocations. Copies of the domain share one budget.
class HostDomain {
    std::shared_ptr<memory_detail::DomainState> state_;
public:
    explicit HostDomain(std::size_t max_bytes)
        : state_(std::make_shared<memory_detail::DomainState>(max_bytes)) {}
    std::size_t budget_bytes() const noexcept { return state_->limit; }
    std::size_t used_bytes() const {
        std::lock_guard lock(state_->mutex);
        return state_->used;
    }
    HostBuffer allocate(std::size_t count) const {
        if (count > std::numeric_limits<std::size_t>::max() / sizeof(Word))
            throw std::length_error("host allocation size overflow");
        auto reservation = std::make_shared<memory_detail::Reservation>(state_);
        const auto bytes = count * sizeof(Word);
        {
            std::lock_guard lock(state_->mutex);
            if (bytes > state_->limit - state_->used)
                throw std::length_error("host memory budget exceeded");
            state_->used += bytes;
            reservation->bytes = bytes;
        }
        return HostBuffer(std::make_shared<memory_detail::BufferState>(reservation, count));
    }
};
} // namespace archcompute
