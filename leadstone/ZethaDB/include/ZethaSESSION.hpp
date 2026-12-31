#pragma once

#include <functional>
#include <memory>
#include <utility>

namespace zetha::session {

// Owns one active database handle. Backends retain their own options and error
// types. As with the underlying handles, callers must synchronize shared use.
template <class Database>
class ZethaSession {
public:
  ZethaSession() = default;
  ZethaSession(const ZethaSession&) = delete;
  ZethaSession& operator=(const ZethaSession&) = delete;
  ZethaSession(ZethaSession&&) noexcept = default;
  ZethaSession& operator=(ZethaSession&&) noexcept = default;

  [[nodiscard]] bool is_open() const noexcept { return database_ != nullptr; }

  // The returned pointer is borrowed until close or successful replacement.
  [[nodiscard]] Database* get() noexcept { return database_.get(); }
  [[nodiscard]] const Database* get() const noexcept { return database_.get(); }
  Database* operator->() noexcept { return get(); }
  const Database* operator->() const noexcept { return get(); }

  // Construct a new handle or install one returned by a successful factory.
  template <class... Args>
  Database& emplace(Args&&... args) {
    database_ = std::make_unique<Database>(std::forward<Args>(args)...);
    return *database_;
  }

  // Open a separate candidate for backends that initialize an instance in place.
  // Keep the active handle if initialization fails, and return the backend status
  // so callers retain its error information.
  template <class Initialize, class IsSuccess, class... Args>
  [[nodiscard]] auto open_with(Initialize&& initialize, IsSuccess&& is_success, Args&&... args) {
    auto candidate = std::make_unique<Database>(std::forward<Args>(args)...);
    auto status = std::invoke(std::forward<Initialize>(initialize), *candidate);
    if (std::invoke(std::forward<IsSuccess>(is_success), std::as_const(status))) {
      database_ = std::move(candidate);
    }
    return status;
  }

  void close() noexcept { database_.reset(); }

private:
  std::unique_ptr<Database> database_;
};

} // namespace zetha::session
