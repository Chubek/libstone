/// @file OpenAIpp/Cancellation.hpp
/// @brief Cooperative cancellation shared by transport and streaming layers.
#pragma once

#include <atomic>
#include <memory>
#include <utility>

#include <OpenAIpp/Error.hpp>

namespace openapipp::core
{
namespace detail
{
struct CancellationState
{
  std::atomic<bool> cancelled{ false };
};
} // namespace detail

/// @brief Read-only, copyable cancellation handle.
class CancellationToken
{
public:
  CancellationToken () = default;

  [[nodiscard]] bool
  cancelled () const noexcept
  {
    return state_ && state_->cancelled.load (std::memory_order_acquire);
  }

  [[nodiscard]] bool
  empty () const noexcept
  {
    return !state_;
  }

  /// @brief Throw CancelledError when cancellation has been requested.
  void
  throw_if_cancelled () const
  {
    if (cancelled ())
      throw CancelledError ();
  }

private:
  explicit CancellationToken (std::shared_ptr<const detail::CancellationState> s)
      : state_ (std::move (s))
  {
  }

  std::shared_ptr<const detail::CancellationState> state_;

  friend class CancellationSource;
};

/// @brief Owner of a cancellation flag.
class CancellationSource
{
public:
  CancellationSource ()
      : state_ (std::make_shared<detail::CancellationState> ())
  {
  }

  [[nodiscard]] CancellationToken
  token () const noexcept
  {
    return CancellationToken (state_);
  }

  /// @brief Request cancellation; idempotent and thread-safe.
  void
  cancel () noexcept
  {
    if (state_)
      state_->cancelled.store (true, std::memory_order_release);
  }

  [[nodiscard]] bool
  cancelled () const noexcept
  {
    return state_ && state_->cancelled.load (std::memory_order_acquire);
  }

private:
  std::shared_ptr<detail::CancellationState> state_;
};
} // namespace openapipp::core
