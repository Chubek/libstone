#pragma once

// Standalone CCAMR embedding seam. This file is not connected to the TeX
// parser or engine; see README.md for the required host-side wiring.
#include <ccamr/ccamr.hpp>

#include <string_view>
#include <utility>

namespace quotex::integrations {

class Ccamr {
public:
    explicit Ccamr(ccamr::StateOptions options = {})
        : engine_(std::move(options)) {}

    Ccamr(const Ccamr&) = delete;
    Ccamr& operator=(const Ccamr&) = delete;

    bool is_open() const noexcept { return engine_.is_open(); }

    // The returned value transports scalars only. CCAMR's non-retained
    // execution converts heap objects to nil before returning.
    ccamr::EmbedResult eval(std::string_view source) {
        return engine_.eval(source);
    }

    // Allows a host to configure limits, capabilities and callbacks explicitly.
    ccamr::Engine& engine() noexcept { return engine_; }
    const ccamr::Engine& engine() const noexcept { return engine_; }

private:
    ccamr::Engine engine_;
};

} // namespace quotex::integrations
