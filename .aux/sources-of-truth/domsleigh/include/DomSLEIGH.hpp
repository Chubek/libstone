/**
 * @file DomSLEIGH.hpp
 * @brief Header-only C++ API for DomSLEIGH (SLEIGH semantic toolkit).
 *
 * This header wraps the DomSLEIGH C ABI (`domsleigh.h`) in an idiomatic,
 * zero-dependency C++17 interface: RAII handles, exceptions, `std::string`
 * ownership, and overloads. It adds no new semantics; every function maps
 * 1:1 onto a `domsleigh_*` C call documented in `include/domsleigh.h`.
 *
 * Usage:
 *
 *   #include "DomSLEIGH.hpp"
 *
 *   domsleigh::Runtime runtime;              // initialize()/shutdown()
 *   domsleigh::Handle arch =
 *       domsleigh::load_processor("x86", "64", true, false);
 *   std::string json = arch.to_json();
 *   std::cout << arch.type() << "\n";
 *
 *   // Or without exceptions:
 *   domsleigh::Handle h(nullptr);
 *   if (!domsleigh::try_parse_file("a.slaspec", "slaspec", h)) {
 *     std::cerr << domsleigh::last_error() << "\n";
 *   }
 *
 * Link against `domsleigh::domsleigh` (the C library); or against
 * `domsleigh::domsleigh_hpp`, which already pulls it in.
 */

#ifndef DOMSLEIGH_HPP
#define DOMSLEIGH_HPP

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "domsleigh.h"

namespace domsleigh {

/// Status codes mirror ::DomsleighStatus one-to-one.
using Status = ::DomsleighStatus;

/// Exception thrown by the throwing overloads. Carries the C status and
/// the message from ::domsleigh_last_error at throw time.
class Error : public std::runtime_error {
public:
  explicit Error(Status status, std::string message)
      : std::runtime_error(std::move(message)), status_(status) {}

  [[nodiscard]] Status status() const noexcept { return status_; }

private:
  Status status_;
};

/// Last error text set by the C layer; empty when no error is pending.
[[nodiscard]] inline std::string last_error() {
  const char *message = ::domsleigh_last_error();
  return message != nullptr ? message : std::string();
}

/// Clear any pending error.
inline void clear_error() { ::domsleigh_clear_error(); }

namespace detail {

[[noreturn]] inline void throw_last(Status fallback) {
  std::string message = last_error();
  if (message.empty()) {
    message = "domsleigh operation failed";
  }
  throw Error(fallback, std::move(message));
}

/// Take ownership of a malloc'd C string; throws on null.
[[nodiscard]] inline std::string take_string(char *text,
                                             Status fallback = DOMSLEIGH_ERR) {
  if (text == nullptr) {
    throw_last(fallback);
  }
  std::string out(text);
  ::domsleigh_free_string(text);
  return out;
}

/// Join items for the `*_csv` C parameters.
[[nodiscard]] inline std::string join_csv(
    const std::vector<std::string> &items) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i != 0) {
      out += ',';
    }
    out += items[i];
  }
  return out;
}

}  // namespace detail

/**
 * RAII owner of a `DomsleighHandle`. Move-only; copying is an explicit
 * retain via the copy constructor argument... use `retain()` for a second
 * owning reference instead.
 */
class Handle {
public:
  Handle() noexcept : handle_(nullptr) {}
  explicit Handle(::DomsleighHandle *handle) noexcept : handle_(handle) {}

  Handle(const Handle &) = delete;
  Handle &operator=(const Handle &) = delete;

  Handle(Handle &&other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
  }
  Handle &operator=(Handle &&other) noexcept {
    if (this != &other) {
      reset();
      handle_ = other.handle_;
      other.handle_ = nullptr;
    }
    return *this;
  }

  ~Handle() { reset(); }

  /// Second owning reference (bums the C refcount).
  [[nodiscard]] Handle retain() const {
    return Handle(::domsleigh_handle_retain(handle_));
  }

  void reset() noexcept {
    if (handle_ != nullptr) {
      ::domsleigh_handle_free(handle_);
      handle_ = nullptr;
    }
  }

  [[nodiscard]] bool has_value() const noexcept { return handle_ != nullptr; }
  explicit operator bool() const noexcept { return has_value(); }

  /// Raw handle for C interop; ownership stays with this object.
  [[nodiscard]] ::DomsleighHandle *get() const noexcept { return handle_; }

  /// Release ownership without freeing (caller frees via C API).
  ::DomsleighHandle *release() noexcept {
    ::DomsleighHandle *raw = handle_;
    handle_ = nullptr;
    return raw;
  }

  /// Python type name of the wrapped object ("object" fallback in C).
  [[nodiscard]] std::string type() const {
    if (handle_ == nullptr) {
      throw Error(DOMSLEIGH_ERR_ARGUMENT, "handle is null");
    }
    const char *name = ::domsleigh_handle_type(handle_);
    return name != nullptr ? name : std::string("object");
  }

  /// Serialize with any supported format ("json" default in C).
  [[nodiscard]] std::string serialize(const std::string &format = "json") const {
    if (handle_ == nullptr) {
      throw Error(DOMSLEIGH_ERR_ARGUMENT, "handle is null");
    }
    return detail::take_string(
        ::domsleigh_serialize(handle_, format.c_str()));
  }

  /// Shorthand for serialize("json").
  [[nodiscard]] std::string to_json() const {
    if (handle_ == nullptr) {
      throw Error(DOMSLEIGH_ERR_ARGUMENT, "handle is null");
    }
    return detail::take_string(::domsleigh_to_json(handle_));
  }

  /// Write serialized form to a file; throws on failure.
  void write_file(const std::string &path,
                  const std::string &format = "json") const {
    if (handle_ == nullptr) {
      throw Error(DOMSLEIGH_ERR_ARGUMENT, "handle is null");
    }
    const int rc = ::domsleigh_write_file(handle_, path.c_str(),
                                          format.c_str());
    if (rc != DOMSLEIGH_OK) {
      detail::throw_last(static_cast<Status>(rc));
    }
  }

private:
  ::DomsleighHandle *handle_;
};

/// RAII runtime guard: initializes DomSLEIGH (and its Python backend) on
/// construction, shuts down on destruction. Non-copyable, movable.
class Runtime {
public:
  Runtime() {
    if (::domsleigh_initialize() != DOMSLEIGH_OK) {
      detail::throw_last(DOMSLEIGH_ERR_PYTHON);
    }
  }

  Runtime(const Runtime &) = delete;
  Runtime &operator=(const Runtime &) = delete;
  Runtime(Runtime &&) noexcept = default;
  Runtime &operator=(Runtime &&) noexcept = default;

  ~Runtime() { ::domsleigh_shutdown(); }
};

// ---------------------------------------------------------------------------
// Parsing
// ---------------------------------------------------------------------------

/// Parse `source` of the given `kind` (empty kind = auto-detect in C).
[[nodiscard]] inline Handle parse(std::string_view source,
                                  std::string_view kind = {}) {
  std::string text(source);
  std::string kind_text(kind);
  ::DomsleighHandle *raw = ::domsleigh_parse(
      text.c_str(), text.size(),
      kind_text.empty() ? nullptr : kind_text.c_str());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

/// Parse a file. Note: the C layer passes the *path* as source text to the
/// generic parser; use the kind-specific loaders below for real files.
[[nodiscard]] inline Handle parse_file(const std::string &path,
                                       std::string_view kind = {}) {
  std::string kind_text(kind);
  ::DomsleighHandle *raw = ::domsleigh_parse_file(
      path.c_str(), kind_text.empty() ? nullptr : kind_text.c_str());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

/// Non-throwing parse_file variant; returns false and leaves `out` empty.
inline bool try_parse_file(const std::string &path, std::string_view kind,
                           Handle &out) noexcept {
  try {
    out = parse_file(path, kind);
    return true;
  } catch (...) {
    out = Handle();
    return false;
  }
}

[[nodiscard]] inline Handle parse_pspec(std::string_view source) {
  std::string text(source);
  ::DomsleighHandle *raw =
      ::domsleigh_parse_pspec(text.c_str(), text.size());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

[[nodiscard]] inline Handle parse_cspec(std::string_view source) {
  std::string text(source);
  ::DomsleighHandle *raw =
      ::domsleigh_parse_cspec(text.c_str(), text.size());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

[[nodiscard]] inline Handle parse_slaspec(std::string_view source) {
  std::string text(source);
  ::DomsleighHandle *raw =
      ::domsleigh_parse_slaspec(text.c_str(), text.size());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

[[nodiscard]] inline Handle parse_pcode_ir(std::string_view source) {
  std::string text(source);
  ::DomsleighHandle *raw =
      ::domsleigh_parse_pcode_ir(text.c_str(), text.size());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

// ---------------------------------------------------------------------------
// Loading
// ---------------------------------------------------------------------------

/// Load an architecture file; empty name = default in C.
[[nodiscard]] inline Handle load_architecture(const std::string &path,
                                              std::string_view name = {}) {
  std::string name_text(name);
  ::DomsleighHandle *raw = ::domsleigh_load_architecture(
      path.c_str(), name_text.empty() ? nullptr : name_text.c_str());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

/// Load a processor database entry. `rich`/`strict` follow C int convention.
[[nodiscard]] inline Handle load_processor(const std::string &processor,
                                           std::string_view variant = {},
                                           bool rich = false,
                                           bool strict = false) {
  std::string variant_text(variant);
  ::DomsleighHandle *raw = ::domsleigh_load_processor(
      processor.c_str(), variant_text.empty() ? nullptr : variant_text.c_str(),
      rich ? 1 : 0, strict ? 1 : 0);
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

[[nodiscard]] inline Handle load_pcps(const std::string &processor,
                                      std::string_view variant = {},
                                      bool strict = false) {
  std::string variant_text(variant);
  ::DomsleighHandle *raw = ::domsleigh_load_pcps(
      processor.c_str(), variant_text.empty() ? nullptr : variant_text.c_str(),
      strict ? 1 : 0);
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

[[nodiscard]] inline Handle load_pdps(const std::string &processor,
                                      std::string_view variant = {},
                                      bool strict = false) {
  std::string variant_text(variant);
  ::DomsleighHandle *raw = ::domsleigh_load_pdps(
      processor.c_str(), variant_text.empty() ? nullptr : variant_text.c_str(),
      strict ? 1 : 0);
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

[[nodiscard]] inline Handle load_richspec(const std::string &path) {
  ::DomsleighHandle *raw = ::domsleigh_load_richspec(path.c_str());
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

// ---------------------------------------------------------------------------
// Requests and listings
// ---------------------------------------------------------------------------

/// Run a request; `items` maps onto the `items_csv` C parameter.
[[nodiscard]] inline Handle request(
    const std::string &processor, std::string_view variant,
    const std::vector<std::string> &items, std::string_view format = {},
    bool strict = false) {
  const std::string items_csv = detail::join_csv(items);
  const std::string variant_text(variant);
  const std::string format_text(format);
  ::DomsleighHandle *raw = ::domsleigh_request(
      processor.c_str(),
      variant_text.empty() ? nullptr : variant_text.c_str(),
      items_csv.c_str(),
      format_text.empty() ? nullptr : format_text.c_str(),
      strict ? 1 : 0);
  if (raw == nullptr) {
    detail::throw_last(DOMSLEIGH_ERR);
  }
  return Handle(raw);
}

/// Request + serialize in one step (owns the returned text).
[[nodiscard]] inline std::string request_dump(
    const std::string &processor, std::string_view variant,
    const std::vector<std::string> &items, std::string_view format = {},
    bool strict = false) {
  const std::string items_csv = detail::join_csv(items);
  const std::string variant_text(variant);
  const std::string format_text(format);
  return detail::take_string(::domsleigh_request_dump(
      processor.c_str(),
      variant_text.empty() ? nullptr : variant_text.c_str(),
      items_csv.c_str(),
      format_text.empty() ? nullptr : format_text.c_str(),
      strict ? 1 : 0));
}

/// JSON text listing known processors.
[[nodiscard]] inline std::string list_processors() {
  return detail::take_string(::domsleigh_list_processors());
}

/// JSON text describing architectures under `root`.
[[nodiscard]] inline std::string discover_architectures(const std::string &root) {
  return detail::take_string(::domsleigh_discover_architectures(root.c_str()));
}

// ---------------------------------------------------------------------------
// Preprocessing (.slaspec / .sinc)
// ---------------------------------------------------------------------------

/// Preprocess source text; `include_paths` maps onto the CSV C parameter.
[[nodiscard]] inline std::string preprocess_text(
    std::string_view source, std::string_view filename = {},
    const std::vector<std::string> &include_paths = {}, bool strict = false) {
  const std::string text(source);
  const std::string file(filename);
  const std::string paths_csv = detail::join_csv(include_paths);
  return detail::take_string(::domsleigh_preprocess_text(
      text.c_str(), text.size(),
      file.empty() ? nullptr : file.c_str(), paths_csv.c_str(),
      strict ? 1 : 0));
}

[[nodiscard]] inline std::string preprocess_file(
    const std::string &path,
    const std::vector<std::string> &include_paths = {}, bool strict = false) {
  const std::string paths_csv = detail::join_csv(include_paths);
  return detail::take_string(::domsleigh_preprocess_file(
      path.c_str(), paths_csv.c_str(), strict ? 1 : 0));
}

/// Defaults-only shorthand (non-strict, no include paths).
[[nodiscard]] inline std::string preprocess(std::string_view source,
                                            std::string_view filename = {}) {
  const std::string text(source);
  const std::string file(filename);
  return detail::take_string(::domsleigh_preprocess(
      text.c_str(), file.empty() ? nullptr : file.c_str()));
}

}  // namespace domsleigh

#endif  // DOMSLEIGH_HPP
