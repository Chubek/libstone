#include <postscript/device.hpp>

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace quoinstone::postscript {

namespace {

bool valid_page_format(DevicePageFormat format) {
    switch (format) {
    case DevicePageFormat::recorded:
    case DevicePageFormat::rgba_raster:
    case DevicePageFormat::logical_page:
        return true;
    }
    return false;
}

bool valid_duplex_mode(DuplexMode mode) {
    switch (mode) {
    case DuplexMode::simplex:
    case DuplexMode::long_edge:
    case DuplexMode::short_edge:
        return true;
    }
    return false;
}

bool valid_finishing_operation(FinishingOperation operation) {
    switch (operation) {
    case FinishingOperation::unspecified:
        return false;
    case FinishingOperation::fold:
    case FinishingOperation::staple:
    case FinishingOperation::trim:
    case FinishingOperation::saddle_stitch:
    case FinishingOperation::perfect_bind:
    case FinishingOperation::case_bind:
        return true;
    }
    return false;
}

} // namespace

void validate_device_job(const DeviceCapabilities& capabilities, const DeviceJobOptions& options) {
    if (!valid_page_format(options.page_format) ||
        std::find(capabilities.page_formats.begin(), capabilities.page_formats.end(),
                  options.page_format) == capabilities.page_formats.end()) {
        throw std::invalid_argument("unsupported device page format");
    }
    if (!valid_duplex_mode(options.duplex) ||
        std::find(capabilities.duplex_modes.begin(), capabilities.duplex_modes.end(),
                  options.duplex) == capabilities.duplex_modes.end()) {
        throw std::invalid_argument("unsupported device duplex mode");
    }
    if (options.copies == 0 || options.copies > capabilities.max_copies) {
        throw std::invalid_argument("unsupported device copy count");
    }
    if (options.media &&
        (options.media->id.empty() ||
         std::none_of(capabilities.media.begin(), capabilities.media.end(),
                      [&](const DeviceMedia& media) { return media.id == options.media->id; }))) {
        throw std::invalid_argument("unsupported device media");
    }
    for (const auto& request : options.finishing) {
        if (!valid_finishing_operation(request.operation) ||
            std::none_of(capabilities.finishing.begin(), capabilities.finishing.end(),
                         [&](const FinishingRequest& supported) {
                             return supported.operation == request.operation &&
                                    supported.profile == request.profile;
                         })) {
            throw std::invalid_argument("unsupported device finishing operation or profile");
        }
    }
}

void DeviceJob::write_recorded_page(std::size_t, const RecordedPage&) {
    throw std::logic_error("driver has no recorded page callback");
}

void DeviceJob::write_raster_page(std::size_t, const RasterPage&) {
    throw std::logic_error("driver has no raster page callback");
}

void DeviceJob::write_logical_page(std::size_t) {
    throw std::logic_error("driver has no logical page callback");
}

void DeviceDriver::validate_job_options(const DeviceJobOptions&) const {}

DeviceJobSink::DeviceJobSink(DeviceDriver& driver, DeviceJobOptions options, Rasterizer* rasterizer)
    : driver_(driver), options_(std::move(options)), rasterizer_(rasterizer) {}

DeviceJobSink::~DeviceJobSink() {
    cancel();
}

void DeviceJobSink::begin_job() {
    if (state_ != DeviceJobState::ready) {
        throw std::logic_error("device job has already been started or cancelled");
    }
    try {
        if (options_.page_format == DevicePageFormat::rgba_raster && !rasterizer_) {
            throw std::invalid_argument("raster device jobs require a rasterizer");
        }
        validate_device_job(driver_.capabilities(), options_);
        driver_.validate_job_options(options_);
        job_ = driver_.begin_job(options_);
        if (!job_) {
            throw std::runtime_error("driver returned no device job");
        }
        state_ = DeviceJobState::active;
    } catch (...) {
        state_ = DeviceJobState::failed;
        throw;
    }
}

void DeviceJobSink::write_page(const RecordedPage& page) {
    if (state_ != DeviceJobState::active) {
        throw std::logic_error("device job is not active");
    }
    try {
        if (pages_written_ == std::numeric_limits<std::size_t>::max()) {
            throw std::overflow_error("too many device job pages");
        }
        const auto number = pages_written_ + 1;
        switch (options_.page_format) {
        case DevicePageFormat::recorded:
            job_->write_recorded_page(number, page);
            break;
        case DevicePageFormat::rgba_raster: {
            const auto raster = rasterizer_->rasterize(page);
            validate_raster_page(raster);
            job_->write_raster_page(number, raster);
            break;
        }
        case DevicePageFormat::logical_page:
            job_->write_logical_page(number);
            break;
        }
        pages_written_ = number;
    } catch (...) {
        cancel_job(DeviceJobState::failed);
        throw;
    }
}

void DeviceJobSink::finish() {
    if (state_ != DeviceJobState::active) {
        throw std::logic_error("device job is not active");
    }
    try {
        job_->finish();
    } catch (...) {
        cancel_job(DeviceJobState::failed);
        throw;
    }
    state_ = DeviceJobState::finished;
    job_.reset();
}

void DeviceJobSink::cancel() noexcept {
    if (state_ == DeviceJobState::active) {
        cancel_job(DeviceJobState::cancelled);
    } else if (state_ == DeviceJobState::ready) {
        state_ = DeviceJobState::cancelled;
    }
}

void DeviceJobSink::cancel_job(DeviceJobState state) noexcept {
    state_ = state;
    job_->cancel();
    job_.reset();
}

Result submit_device_document(DeviceJobSink& sink, std::string_view source,
                              SessionOptions session_options) {
    if (session_options.output) {
        throw std::invalid_argument("device submission supplies its own output sink");
    }
    session_options.output = &sink;
    Session session(session_options);
    sink.begin_job();
    try {
        auto result = session.evaluate(source);
        if (result.error.empty()) {
            sink.finish();
        } else {
            sink.cancel();
        }
        return result;
    } catch (...) {
        sink.cancel();
        throw;
    }
}

} // namespace quoinstone::postscript
