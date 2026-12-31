#pragma once
#include <archlld/link.hpp>
namespace archlld {
enum class NativeMode {partial,shared,pie};
bool native_provider_available() noexcept;
// Explicit ObjChain provider, structural verification only. Dependencies are
// literal DT_NEEDED names, not auto-discovered or loaded by the link process.
Bytes native_link(const archbfo::Registry&,const std::vector<Input>&,NativeMode,
                  std::string_view entry="_start",const std::vector<std::string>& needed={});
}
