#pragma once

#include <cephyr/CephyrSDK.h>

#include <memory>
#include <span>
#include <string>

namespace cephyr {

class Diagnostics;
struct ExtensionConfig;

// Owns the script states and callback registrations for one compilation.
class CcamrExtensions {
  public:
    CcamrExtensions();
    ~CcamrExtensions();

    // The base SDK, if provided, has already passed driver validation.
    bool load(const ExtensionConfig &config, std::span<const std::string> command_line,
              bool allow_ppx, const cephyr_sdk *base, Diagnostics &diagnostics);
    const cephyr_sdk *sdk() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cephyr
