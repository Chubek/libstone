#ifndef TRACEML_SDK_HPP
#define TRACEML_SDK_HPP
#include <traceml/sdk.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace traceml::sdk {
using Bytes = std::vector<std::uint8_t>;

struct Limits {
  std::size_t input = 16u * 1024u * 1024u;
  std::size_t output = 16u * 1024u * 1024u;
  std::size_t diagnostics = 64u * 1024u;
};

struct Capability {
  std::uint32_t kind;
  std::string plugin, id, input_format, output_format;
};

struct Result {
  std::int32_t status = TRACEML_SDK_FAILED;
  Bytes output;
  std::string diagnostics;
};

struct Stage {
  std::string_view capability;
  // Optional format check on run_pipeline only; empty means infer from the
  // selected plugin or previous stage.
  std::string_view expected_output_format{};
};

// Registry owns open native modules, never unloads a module in use and
// rejects duplicate plugin and capability IDs. Externally serialize access,
// including calls to a non-thread-safe plugin across registry instances.
class Registry {
public:
  Registry();
  ~Registry();
  Registry(const Registry &) = delete;
  Registry &operator=(const Registry &) = delete;

  // Trusted explicit absolute paths only; errors throw std::runtime_error.
  void load(const std::filesystem::path &module);
  std::vector<Capability> list() const;
  Result run(std::string_view id, std::span<const std::uint8_t> input,
             Limits limits = {}) const;
  // Validate all formats before invoking any plugin. Run stages serially;
  // don't invoke downstream stages after a non-OK result.
  Result run_pipeline(std::span<const Stage> stages, std::string_view input_format,
      std::span<const std::uint8_t> input, Limits limits = {}) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

std::string_view kind_name(std::uint32_t kind);
std::string_view status_name(std::int32_t status);
}
#endif
