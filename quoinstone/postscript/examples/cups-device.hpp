#pragma once

#include <postscript/device.hpp>

#include <cups/cups.h>

namespace quoinstone::postscript::examples {

// Host-selected CUPS/IPP destination accepting PDF. The destination and
// rasterizer are borrowed and must outlive the driver and its jobs.
class CupsDeviceDriver final : public DeviceDriver {
public:
    CupsDeviceDriver(cups_dest_t& destination, Rasterizer& rasterizer, std::string title);
    ~CupsDeviceDriver() override;

    DeviceCapabilities capabilities() const override;
    std::unique_ptr<DeviceJob> begin_job(const DeviceJobOptions& options) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quoinstone::postscript::examples
