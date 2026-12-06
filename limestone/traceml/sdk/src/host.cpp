#include <traceml/sdk.hpp>

#include <dyninvoke.h>
#include <dynload.h>

#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace traceml::sdk {
namespace {
constexpr std::size_t max_capabilities = 256;
constexpr std::size_t max_modules = 256;
constexpr std::size_t max_name_size = 127;

using Module = std::unique_ptr<tdyn_library_t, decltype(&tdyn_library_close)>;
using Call = std::unique_ptr<dinv_cif_t, decltype(&dinv_cif_destroy)>;

std::runtime_error loader_error(std::string_view action, const char *details) {
  return std::runtime_error(std::string(action) + ": " +
      (details && *details ? details : "no loader diagnostic"));
}

Call cif(const dinv_type_t *ret, std::size_t count,
         const dinv_type_t *const *args) {
  dinv_cif_t *raw = nullptr;
  if (dinv_cif_create(DINV_ABI_AUTO, ret, count, args, &raw) != DINV_OK)
    throw loader_error("cannot construct SDK call interface", dinv_last_error());
  return Call(raw, &dinv_cif_destroy);
}

std::string checked_name(const char *s, const char *field) {
  if (s) {
    for (std::size_t n = 0; n <= max_name_size; ++n) {
      const auto c = static_cast<unsigned char>(s[n]);
      if (!c && n) return std::string(s, n);
      if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' ||
             c == '+' || c == '/' || c == ':'))
        break;
    }
  }
  throw std::runtime_error(std::string("invalid plugin ") + field);
}

template<class Buffer> struct Sink {
  Buffer &bytes;
  std::size_t limit;
  std::int32_t status = TRACEML_SDK_OK;
  static std::int32_t write(void *opaque, const std::uint8_t *p, std::size_t n) noexcept {
    auto &s = *static_cast<Sink *>(opaque);
    if (s.status != TRACEML_SDK_OK) return s.status;
    if (!n) return TRACEML_SDK_OK;
    if (!p) return s.status = TRACEML_SDK_FAILED;
    if (n > s.limit - s.bytes.size()) return s.status = TRACEML_SDK_LIMIT;
    try {
      using Element = typename Buffer::value_type;
      const auto *first = reinterpret_cast<const Element *>(p);
      s.bytes.insert(s.bytes.end(), first, first + n);
      return TRACEML_SDK_OK;
    } catch (...) {
      return s.status = TRACEML_SDK_FAILED;
    }
  }
  traceml_sdk_sink_v1 wrapper() { return {this, &write}; }
};

Result failure(std::int32_t status, std::string message) {
  return {status, {}, std::move(message)};
}
}  // namespace

std::string_view kind_name(std::uint32_t kind) {
  switch (kind) {
    case TRACEML_SDK_MACHINE: return "machine";
    case TRACEML_SDK_FRONTEND: return "frontend";
    case TRACEML_SDK_BACKEND: return "backend";
    case TRACEML_SDK_ANALYSIS: return "analysis";
    case TRACEML_SDK_REWRITE: return "rewrite";
    case TRACEML_SDK_VALIDATION: return "validation";
    case TRACEML_SDK_VERIFICATION: return "verification";
    default: return {};
  }
}

std::string_view status_name(std::int32_t status) {
  switch (status) {
    case TRACEML_SDK_OK: return "ok";
    case TRACEML_SDK_INVALID_INPUT: return "invalid input";
    case TRACEML_SDK_UNSUPPORTED: return "unsupported";
    case TRACEML_SDK_FAILED: return "failed";
    case TRACEML_SDK_LIMIT: return "limit";
    case TRACEML_SDK_UNKNOWN: return "unknown";
    case TRACEML_SDK_REJECTED: return "rejected";
    default: return {};
  }
}

struct Registry::Impl {
  struct Entry {
    Capability info;
    void *run;
  };
  std::vector<Module> modules;
  std::set<std::string, std::less<>> plugins;
  std::map<std::string, Entry, std::less<>> capabilities;
  Call run_call{nullptr, &dinv_cif_destroy};
};

Registry::Registry() : impl_(std::make_unique<Impl>()) {}
Registry::~Registry() = default;

void Registry::load(const std::filesystem::path &module) {
  if (!module.is_absolute())
    throw std::runtime_error("SDK plugin path must be absolute");
  const auto native = module.string();
  if (native.find('\0') != std::string::npos)
    throw std::runtime_error("SDK plugin path contains a NUL");
  if (impl_->modules.size() >= max_modules)
    throw std::runtime_error("SDK plugin registry is full");
  if (!dinv_abi_can_execute(DINV_ABI_AUTO))
    throw std::runtime_error("dyninvoke cannot execute this host ABI");

  tdyn_library_t *raw = nullptr;
  if (tdyn_library_open(native.c_str(), TDYN_OPEN_NOW | TDYN_OPEN_LOCAL, &raw) != TDYN_OK)
    throw loader_error("cannot open SDK plugin", tdyn_last_error());
  Module owner(raw, &tdyn_library_close);

  void *query = nullptr;
  if (tdyn_library_symbol(owner.get(), TRACEML_SDK_QUERY_V1, &query) != TDYN_OK || !query)
    throw loader_error("cannot resolve SDK query symbol", tdyn_last_error());
  const traceml_sdk_plugin_v1 *plugin = nullptr;
  const auto query_call = cif(&dinv_type_ptr, 0, nullptr);
  if (dinv_call(query_call.get(), query, &plugin, nullptr) != DINV_OK)
    throw loader_error("cannot call SDK query symbol", dinv_last_error());
  if (!plugin || plugin->abi_version != TRACEML_SDK_ABI_V1 ||
      plugin->struct_size != sizeof(*plugin))
    throw std::runtime_error("incompatible TraceML SDK ABI v1 descriptor");
  if (!plugin->capabilities || !plugin->capability_count ||
      plugin->capability_count > max_capabilities)
    throw std::runtime_error("invalid plugin capability count or table");
  auto name = checked_name(plugin->plugin_id, "ID");
  if (impl_->plugins.contains(name))
    throw std::runtime_error("duplicate SDK plugin: " + name);

  // Build new registry state off to the side and commit only after every
  // capability is checked. No plugin descriptors or borrowed strings escape.
  auto next = impl_->capabilities;
  for (std::size_t i = 0; i < plugin->capability_count; ++i) {
    const auto &c = plugin->capabilities[i];
    if (c.struct_size != sizeof(c) || kind_name(c.kind).empty() || !c.run)
      throw std::runtime_error("malformed SDK capability descriptor");
    auto id = checked_name(c.id, "capability ID");
    Capability info{c.kind, name, id, checked_name(c.input_format, "input format"),
                                    checked_name(c.output_format, "output format")};
    // dyninvoke accepts an address carrier rather than a C function type.
    // The executing ABI is checked above; none with separate pointer sizes
    // are supported by this transport.
    static_assert(sizeof(c.run) == sizeof(void *));
    void *run{};
    std::memcpy(&run, &c.run, sizeof(run));
    if (!next.emplace(id, Impl::Entry{std::move(info), run}).second)
      throw std::runtime_error("duplicate SDK capability: " + id);
  }

  auto plugins = impl_->plugins;
  plugins.insert(std::move(name));
  if (!impl_->run_call) {
    const dinv_type_t *args[]{
      &dinv_type_ptr,
      sizeof(std::size_t) == 8 ? &dinv_type_u64 : &dinv_type_u32,
      &dinv_type_ptr, &dinv_type_ptr
    };
    impl_->run_call = cif(&dinv_type_i32, 4, args);
  }
  impl_->modules.push_back(std::move(owner));
  impl_->plugins.swap(plugins);
  impl_->capabilities.swap(next);
}

std::vector<Capability> Registry::list() const {
  std::vector<Capability> result;
  result.reserve(impl_->capabilities.size());
  for (const auto &entry : impl_->capabilities)
    result.push_back(entry.second.info);
  return result;
}

Result Registry::run(std::string_view id, std::span<const std::uint8_t> input,
                     Limits limits) const {
  const auto cap = impl_->capabilities.find(id);
  if (cap == impl_->capabilities.end())
    return failure(TRACEML_SDK_UNSUPPORTED, "unknown capability: " + std::string(id));
  if (input.size() > limits.input)
    return failure(TRACEML_SDK_LIMIT, "input exceeds host limit");

  Result r;
  Sink output{r.output, limits.output};
  Sink diagnostics{r.diagnostics, limits.diagnostics};
  const auto out_v = output.wrapper();
  const auto diag_v = diagnostics.wrapper();
  auto in = input.data();
  auto n = input.size();
  auto out = &out_v;
  auto diag = &diag_v;
  void *args[]{&in, &n, &out, &diag};
  if (dinv_call(impl_->run_call.get(), cap->second.run, &r.status, args) != DINV_OK)
    return failure(TRACEML_SDK_FAILED, loader_error("SDK invocation", dinv_last_error()).what());
  if (output.status != TRACEML_SDK_OK || diagnostics.status != TRACEML_SDK_OK)
    return failure(output.status != TRACEML_SDK_OK ? output.status : diagnostics.status,
                   "plugin could not write to the bounded SDK sink");
  if (status_name(r.status).empty())
    return failure(TRACEML_SDK_FAILED, "plugin returned an unknown SDK status");
  if (r.status != TRACEML_SDK_OK)
    r.output.clear();
  return r;
}

Result Registry::run_pipeline(std::span<const Stage> stages, std::string_view input_format,
                              std::span<const std::uint8_t> input, Limits limits) const {
  if (stages.empty() || stages.size() > max_capabilities)
    return failure(TRACEML_SDK_INVALID_INPUT, "invalid SDK pipeline length");
  for (const auto &stage : stages) {
    const auto cap = impl_->capabilities.find(stage.capability);
    if (cap == impl_->capabilities.end())
      return failure(TRACEML_SDK_UNSUPPORTED, "unknown capability: " + std::string(stage.capability));
    if (cap->second.info.input_format != input_format ||
        (!stage.expected_output_format.empty() &&
           cap->second.info.output_format != stage.expected_output_format))
      return failure(TRACEML_SDK_INVALID_INPUT, "SDK pipeline format mismatch at " +
                     std::string(stage.capability));
    input_format = cap->second.info.output_format;
  }
  Result result;
  std::string diagnostics;
  for (const auto &stage : stages) {
    auto next = run(stage.capability, input, limits);
    if (next.diagnostics.size() > limits.diagnostics - diagnostics.size())
      return failure(TRACEML_SDK_LIMIT, "SDK pipeline diagnostics exceed host limit");
    diagnostics.append(next.diagnostics);
    result = std::move(next);
    if (result.status != TRACEML_SDK_OK) break;
    input = result.output;
  }
  result.diagnostics = std::move(diagnostics);
  return result;
}
}  // namespace traceml::sdk
