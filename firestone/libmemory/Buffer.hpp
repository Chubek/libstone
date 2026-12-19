#pragma once
#include "Alloc.hpp"
#include <algorithm>
#include <cstring>

namespace firestone::memory {

class Buffer {
public:
    explicit Buffer(std::size_t size = 0) : storage_(size), size_(size) {
        if (size) std::memset(storage_.data(), 0, size);
    }
    Buffer(const Buffer& other) : Buffer(other.size_) {
        if (size_) std::memcpy(data(), other.data(), size_);
    }
    Buffer& operator=(const Buffer& other) { Buffer copy(other); swap(copy); return *this; }
    Buffer(Buffer&& other) noexcept : storage_(std::move(other.storage_)), size_(std::exchange(other.size_, 0)) {}
    Buffer& operator=(Buffer&& other) noexcept { Buffer moved(std::move(other)); swap(moved); return *this; }
    void swap(Buffer& other) noexcept { storage_.swap(other.storage_); std::swap(size_, other.size_); }
    std::byte* data() noexcept { return static_cast<std::byte*>(storage_.data()); }
    const std::byte* data() const noexcept { return static_cast<const std::byte*>(storage_.data()); }
    std::size_t size() const noexcept { return size_; }
    std::size_t capacity() const noexcept { return storage_.size(); }
    std::byte& at(std::size_t index) { if (index >= size_) throw std::out_of_range("buffer index"); return data()[index]; }
    const std::byte& at(std::size_t index) const { if (index >= size_) throw std::out_of_range("buffer index"); return data()[index]; }
    void reserve(std::size_t capacity) {
        if (capacity <= this->capacity()) return;
        Allocation replacement(capacity);
        if (size_) std::memcpy(replacement.data(), data(), size_);
        storage_.swap(replacement);
    }
    void resize(std::size_t size) {
        reserve(size);
        if (size > size_) std::memset(data() + size_, 0, size - size_);
        size_ = size;
    }
    void erase(std::size_t offset, std::size_t bytes) {
        if (offset > size_ || bytes > size_ - offset) throw std::out_of_range("buffer erase");
        if (!bytes) return;
        const auto tail = size_ - offset - bytes;
        if (tail) std::memmove(data() + offset, data() + offset + bytes, tail);
        size_ -= bytes;
    }
    // The source may point into this buffer, even across reallocation.
    void append(const void* source, std::size_t bytes) {
        if (!bytes) return;
        if (!source) throw std::invalid_argument("null buffer source");
        if (bytes > std::numeric_limits<std::size_t>::max() - size_) throw std::overflow_error("buffer size overflows");
        if (bytes <= capacity() - size_) {
            std::memmove(data() + size_, source, bytes);
        } else {
            // Copy both ranges while the original allocation is still alive.
            Allocation replacement(size_ + bytes);
            if (size_) std::memcpy(replacement.data(), data(), size_);
            std::memcpy(static_cast<std::byte*>(replacement.data()) + size_, source, bytes);
            storage_.swap(replacement);
        }
        size_ += bytes;
    }
private:
    Allocation storage_;
    std::size_t size_ = 0;
};

} // namespace firestone::memory
