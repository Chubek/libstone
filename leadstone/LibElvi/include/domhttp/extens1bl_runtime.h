#ifndef DOMHTTP_EXTENS1BL_RUNTIME_H
#define DOMHTTP_EXTENS1BL_RUNTIME_H

#include "domhttp/runtime.h"
#include <cstddef>

namespace domhttp {

enum class Extens1blLanguage { ccamr, lazuli, xtl };

// Each request evaluates a trusted script in its own Extens1bl session.
class Extens1blRuntime final : public Runtime {
public:
    static constexpr std::size_t max_source_size = 1024 * 1024;

    explicit Extens1blRuntime(Extens1blLanguage language);
    ~Extens1blRuntime() override;

    std::string name() const override;
    bool available() const noexcept;

    // The SDK has no compile-only entry point; evaluation errors are reported
    // on execution. Loading does not run the script.
    bool load_program(std::string_view name, std::string_view source) override;
    std::optional<Response> execute(std::string_view name, const Request& req) override;
    bool has_program(std::string_view name) const override;

private:
    struct Impl;
    const Extens1blLanguage language_;
    std::unique_ptr<Impl> impl_;
};

} // namespace domhttp

#endif
