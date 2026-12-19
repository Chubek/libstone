#pragma once

#include <postscript/output.hpp>
#include <postscript/session.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace quoinstone::postscript {

enum class DevicePageFormat { recorded, rgba_raster, logical_page };
enum class DuplexMode { simplex, long_edge, short_edge };
enum class FinishingOperation { unspecified, fold, staple, trim, saddle_stitch, perfect_bind, case_bind };

struct DeviceMedia {
    std::string id; // Driver-advertised stock identifier.
};

struct FinishingRequest {
    FinishingOperation operation = FinishingOperation::unspecified;
    std::string profile; // Empty selects the advertised default for this operation.
};

struct DeviceJobOptions {
    DevicePageFormat page_format = DevicePageFormat::recorded;
    DuplexMode duplex = DuplexMode::simplex;
    std::optional<DeviceMedia> media; // Absent selects the driver's default stock.
    std::size_t copies = 1;
    std::vector<FinishingRequest> finishing; // In requested processing order.
};

struct DeviceCapabilities {
    std::vector<DevicePageFormat> page_formats;
    std::vector<DuplexMode> duplex_modes{DuplexMode::simplex};
    std::vector<DeviceMedia> media;
    std::size_t max_copies = 1;
    std::vector<FinishingRequest> finishing;
};

// Throws std::invalid_argument for a malformed request or an unsupported option.
// Combination and document-specific constraints belong to the driver.
void validate_device_job(const DeviceCapabilities& capabilities, const DeviceJobOptions& options);

class DeviceJob {
public:
    virtual ~DeviceJob() = default;

    // Override the callbacks for the advertised page formats. Numbers are one-based
    // and count document pages, with one callback per output page, independent of copies.
    // Page references are borrowed for the duration of the callback.
    virtual void write_recorded_page(std::size_t number, const RecordedPage& page);
    virtual void write_raster_page(std::size_t number, const RasterPage& page);
    virtual void write_logical_page(std::size_t number);
    virtual void finish() = 0;
    virtual void cancel() noexcept = 0;
};

class DeviceDriver {
public:
    virtual ~DeviceDriver() = default;

    // Capability reporting and option validation are side-effect-free.
    virtual DeviceCapabilities capabilities() const = 0;
    virtual void validate_job_options(const DeviceJobOptions& options) const;

    // A successful call transfers a live job to the sink. If opening throws before
    // handing over the job, the driver is responsible for cleaning up the partial open.
    virtual std::unique_ptr<DeviceJob> begin_job(const DeviceJobOptions& options) = 0;
};

enum class DeviceJobState { ready, active, finished, cancelled, failed };

// A single-use host-selected output sink. The borrowed driver and optional rasterizer
// must outlive the sink. Calls are synchronous and must be serialized and non-reentrant.
class DeviceJobSink final : public OutputSink {
public:
    explicit DeviceJobSink(DeviceDriver& driver, DeviceJobOptions options = {},
                           Rasterizer* rasterizer = nullptr);
    ~DeviceJobSink() override;

    DeviceJobSink(const DeviceJobSink&) = delete;
    DeviceJobSink& operator=(const DeviceJobSink&) = delete;

    DeviceJobState state() const noexcept { return state_; }
    void begin_job();
    void write_page(const RecordedPage& page) override;
    void finish();
    void cancel() noexcept;

private:
    void cancel_job(DeviceJobState state) noexcept;

    DeviceDriver& driver_;
    DeviceJobOptions options_;
    Rasterizer* rasterizer_;
    std::unique_ptr<DeviceJob> job_;
    DeviceJobState state_ = DeviceJobState::ready;
    std::size_t pages_written_ = 0;
};

// Evaluates one complete document in a fresh session and finishes the ready
// sink on success. A PostScript error is returned and cancels the job. A host
// exception cancels an active job and propagates. The output must be unset in
// session_options, as this function supplies the sink.
Result submit_device_document(DeviceJobSink& sink, std::string_view source,
                              SessionOptions session_options = {});

} // namespace quoinstone::postscript
