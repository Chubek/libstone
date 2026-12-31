#pragma once
// C++ typed embedding boundary. The C SDK ABI remains unchanged. Values and
// CCAMR state are borrowed only during callbacks; copy data before returning.
#include <ccamr/state.hpp>
#include <span>
#include <string>
#include <string_view>
#include "TillyCore.h"

namespace tilly {
class EmbeddedHost {
public:
    virtual ~EmbeddedHost() = default;
    // operation is "call", "signature", or "list". For call/signature,
    // the first argument is the registry name; remaining args are values.
    virtual ccamr::Value invoke(ccamr::State&, std::string_view operation,
                               std::span<const ccamr::Value>) = 0;
    // Called exactly once on success, while the result's VM is still alive.
    virtual void result(ccamr::State&, const ccamr::Value&) = 0;
};
// Runs a complete, validated Program in a fresh SDK. No HTTP listener or
// CLI procedure selection is allowed. Trusted scripts only; system forms
// and native kernel imports retain their existing trust/host permissions.
// Calls are thread-confined; recursive Tilly runs on the same thread fail.
tilly_status_t run_embedded(std::string_view source, EmbeddedHost& host,
                            std::string& diagnostic);
}
