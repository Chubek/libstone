#include "cups-device.hpp"

#include <cairo-pdf.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace quoinstone::postscript::examples {
namespace {

constexpr auto pdf_format = "application/pdf";
constexpr int connect_timeout_ms = 3000;

using Connection = std::unique_ptr<http_t, decltype(&httpClose)>;
using DestinationInfo = std::unique_ptr<cups_dinfo_t, decltype(&cupsFreeDestInfo)>;
using Surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>;
using Drawing = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>;

struct CloseFile {
    void operator()(std::FILE* file) const noexcept { std::fclose(file); }
};

using File = std::unique_ptr<std::FILE, CloseFile>;

[[noreturn]] void cups_error(const char* operation) {
    throw std::runtime_error(std::string(operation) + ": " + cupsLastErrorString());
}

Connection connect(cups_dest_t& destination) noexcept {
    char resource[1024];
    // A URI-only destination must go directly to that device. Without this
    // flag CUPS can reuse a temporary local queue with the same destination name.
    const auto flags = cupsGetOption("printer-uri-supported", destination.num_options, destination.options)
        ? CUPS_DEST_FLAGS_NONE : CUPS_DEST_FLAGS_DEVICE;
    Connection connection(cupsConnectDest(&destination, flags, connect_timeout_ms, nullptr,
                                          resource, sizeof(resource), nullptr, nullptr), httpClose);
    if (connection) {
        httpSetTimeout(connection.get(), 15.0, nullptr, nullptr);
    }
    return connection;
}

DestinationInfo destination_info(const Connection& connection, cups_dest_t& destination) {
    if (!connection) {
        cups_error("connecting to print destination");
    }
    DestinationInfo info(cupsCopyDestInfo(connection.get(), &destination), cupsFreeDestInfo);
    if (!info) {
        cups_error("querying print destination");
    }
    return info;
}

constexpr std::pair<DuplexMode, const char*> sides[] = {
    {DuplexMode::simplex, "one-sided"},
    {DuplexMode::long_edge, "two-sided-long-edge"},
    {DuplexMode::short_edge, "two-sided-short-edge"},
};

const char* ipp_sides(DuplexMode mode) {
    for (const auto& entry : sides) {
        if (entry.first == mode) {
            return entry.second;
        }
    }
    throw std::invalid_argument("invalid duplex mode");
}

class CupsOptions {
public:
    CupsOptions() = default;
    ~CupsOptions() { cupsFreeOptions(count, values); }
    CupsOptions(const CupsOptions&) = delete;
    CupsOptions& operator=(const CupsOptions&) = delete;

    void add(const char* name, const char* value) {
        const auto next_count = cupsAddOption(name, value, count, &values);
        if (next_count <= count) {
            throw std::runtime_error("adding CUPS job option failed");
        }
        count = next_count;
    }

    int count = 0;
    cups_option_t* values = nullptr;
};

void check_cairo(cairo_status_t status) {
    if (status != CAIRO_STATUS_SUCCESS) {
        throw std::runtime_error(cairo_status_to_string(status));
    }
}

cairo_status_t write_pdf(void* file, const unsigned char* data, unsigned int size) {
    return std::fwrite(data, 1, size, static_cast<std::FILE*>(file)) == size
               ? CAIRO_STATUS_SUCCESS : CAIRO_STATUS_WRITE_ERROR;
}

double points(int hundredths_mm) {
    return hundredths_mm * 72.0 / 2540.0;
}

std::uint32_t on_white(unsigned color, unsigned alpha) {
    return (color * alpha + 255 * (255 - alpha) + 127) / 255;
}

bool supports_operation(ipp_attribute_t* operations, ipp_op_t operation) {
    for (int i = 0; operations && i < ippGetCount(operations); ++i) {
        if (ippGetInteger(operations, i) == operation) {
            return true;
        }
    }
    return false;
}

class CupsJob final : public DeviceJob {
public:
    CupsJob(cups_dest_t& destination, Rasterizer& rasterizer, std::string title,
            DeviceJobOptions options, const cups_size_t& media)
        : destination_(destination), rasterizer_(rasterizer), title_(std::move(title)),
          options_(std::move(options)),
          width_(points(media.width)), height_(points(media.length)),
          file_(std::tmpfile()), pdf_(nullptr, cairo_surface_destroy) {
        if (!file_) {
            throw std::runtime_error("opening temporary print spool failed");
        }
        pdf_.reset(cairo_pdf_surface_create_for_stream(write_pdf, file_.get(), width_, height_));
        check_cairo(cairo_surface_status(pdf_.get()));
    }

    ~CupsJob() override { cancel(); }

    void write_recorded_page(std::size_t, const RecordedPage& page) override {
        // IPP media dimensions are in hundredths of a millimeter; PostScript
        // PageSize values for the same nominal stock may be rounded to points.
        if (!std::isfinite(page.width_points) || !std::isfinite(page.height_points) ||
            page.width_points <= 0 || page.height_points <= 0 ||
            std::abs(page.width_points - width_) > 0.5 ||
            std::abs(page.height_points - height_) > 0.5) {
            throw std::invalid_argument("PostScript PageSize does not match the selected print stock");
        }
        auto raster = rasterizer_.rasterize(page);
        validate_raster_page(raster);
        constexpr auto max_dimension = std::numeric_limits<int>::max();
        if (raster.width > max_dimension || raster.height > max_dimension) {
            throw std::invalid_argument("raster dimensions exceed Cairo limits");
        }

        const auto width = static_cast<int>(raster.width);
        const auto height = static_cast<int>(raster.height);
        Surface image(cairo_image_surface_create(CAIRO_FORMAT_RGB24, width, height),
                      cairo_surface_destroy);
        check_cairo(cairo_surface_status(image.get()));
        auto* data = cairo_image_surface_get_data(image.get());
        const auto stride = static_cast<std::size_t>(cairo_image_surface_get_stride(image.get()));
        const auto* rgba = raster.rgba.data();
        for (std::size_t y = 0; y < raster.height; ++y) {
            auto* pixel = data + y * stride;
            for (std::size_t x = 0; x < raster.width; ++x, rgba += 4, pixel += 4) {
                const auto rgb = on_white(rgba[0], rgba[3]) << 16 |
                                 on_white(rgba[1], rgba[3]) << 8 | on_white(rgba[2], rgba[3]);
                std::memcpy(pixel, &rgb, sizeof(rgb));
            }
        }
        cairo_surface_mark_dirty(image.get());

        Drawing drawing(cairo_create(pdf_.get()), cairo_destroy);
        cairo_scale(drawing.get(), width_ / width, height_ / height);
        cairo_set_source_surface(drawing.get(), image.get(), 0, 0);
        cairo_pattern_set_filter(cairo_get_source(drawing.get()), CAIRO_FILTER_NEAREST);
        cairo_paint(drawing.get());
        cairo_show_page(drawing.get());
        check_cairo(cairo_status(drawing.get()));
        has_pages_ = true;
    }

    void finish() override {
        if (!has_pages_) {
            throw std::invalid_argument("cannot submit a print job without pages");
        }
        cairo_surface_finish(pdf_.get());
        check_cairo(cairo_surface_status(pdf_.get()));
        if (std::fflush(file_.get()) != 0 || std::fseek(file_.get(), 0, SEEK_SET) != 0) {
            throw std::runtime_error("preparing temporary print spool failed");
        }

        const auto connection = connect(destination_);
        const auto info = destination_info(connection, destination_);
        CupsOptions job_options;
        job_options.add("ipp-attribute-fidelity", "true");
        job_options.add("sides", ipp_sides(options_.duplex));
        job_options.add("media", options_.media->id.c_str());
        job_options.add("copies", std::to_string(options_.copies).c_str());
        if (cupsCreateDestJob(connection.get(), &destination_, info.get(), &job_id_, title_.c_str(),
                              job_options.count, job_options.values) != IPP_STATUS_OK || job_id_ <= 0) {
            cups_error("creating print job");
        }
        if (cupsStartDestDocument(connection.get(), &destination_, info.get(), job_id_, title_.c_str(),
                                  pdf_format, 0, nullptr, 1) != HTTP_STATUS_CONTINUE) {
            cups_error("starting PDF submission");
        }

        char buffer[16384];
        while (const auto size = std::fread(buffer, 1, sizeof(buffer), file_.get())) {
            if (cupsWriteRequestData(connection.get(), buffer, size) != HTTP_STATUS_CONTINUE) {
                cups_error("uploading PDF");
            }
        }
        if (std::ferror(file_.get())) {
            throw std::runtime_error("reading temporary print spool failed");
        }
        if (cupsFinishDestDocument(connection.get(), &destination_, info.get()) != IPP_STATUS_OK) {
            cups_error("finishing PDF submission");
        }
        job_id_ = 0;
    }

    void cancel() noexcept override {
        if (job_id_ > 0) {
            // A failed upload may leave its original connection unusable.
            if (const auto connection = connect(destination_)) {
                cupsCancelDestJob(connection.get(), &destination_, job_id_);
            }
            job_id_ = 0;
        }
    }

private:
    cups_dest_t& destination_;
    Rasterizer& rasterizer_;
    std::string title_;
    DeviceJobOptions options_;
    double width_;
    double height_;
    File file_;
    Surface pdf_;
    bool has_pages_ = false;
    int job_id_ = 0;
};

} // namespace

struct CupsDeviceDriver::Impl {
    cups_dest_t& destination;
    Rasterizer& rasterizer;
    std::string title;
    DeviceCapabilities capabilities;
};

CupsDeviceDriver::CupsDeviceDriver(cups_dest_t& destination, Rasterizer& rasterizer, std::string title)
    : impl_(new Impl{destination, rasterizer, std::move(title), {}}) {
    const auto connection = connect(destination);
    const auto info = destination_info(connection, destination);
    auto& capabilities = impl_->capabilities;
    auto* operations = cupsFindDestSupported(connection.get(), &destination, info.get(), "operations");
    if (supports_operation(operations, IPP_OP_CREATE_JOB) &&
        supports_operation(operations, IPP_OP_SEND_DOCUMENT) &&
        cupsCheckDestSupported(connection.get(), &destination, info.get(), "document-format", pdf_format)) {
        capabilities.page_formats.push_back(DevicePageFormat::recorded);
    }
    capabilities.duplex_modes.clear();
    for (const auto& entry : sides) {
        if (cupsCheckDestSupported(connection.get(), &destination, info.get(), "sides", entry.second)) {
            capabilities.duplex_modes.push_back(entry.first);
        }
    }
    if (auto* copies = cupsFindDestSupported(connection.get(), &destination, info.get(), "copies")) {
        if (ippGetValueTag(copies) == IPP_TAG_RANGE && ippGetCount(copies) == 1) {
            int upper = 0;
            const auto lower = ippGetRange(copies, 0, &upper);
            if (lower == 1 && upper >= lower) {
                capabilities.max_copies = static_cast<std::size_t>(upper);
            }
        }
    }
    auto* media = cupsFindDestSupported(connection.get(), &destination, info.get(), "media");
    for (int i = 0; media && i < ippGetCount(media); ++i) {
        const auto* name = ippGetString(media, i, nullptr);
        cups_size_t size{};
        if (name && cupsGetDestMediaByName(connection.get(), &destination, info.get(), name, 0, &size) &&
            size.width > 0 && size.length > 0) {
            capabilities.media.push_back({name});
        }
    }
}

CupsDeviceDriver::~CupsDeviceDriver() = default;

DeviceCapabilities CupsDeviceDriver::capabilities() const {
    return impl_->capabilities;
}

std::unique_ptr<DeviceJob> CupsDeviceDriver::begin_job(const DeviceJobOptions& options) {
    validate_device_job(impl_->capabilities, options);
    auto& destination = impl_->destination;
    const auto connection = connect(destination);
    const auto info = destination_info(connection, destination);
    auto resolved = options;
    if (!resolved.media) {
        auto* default_media = cupsFindDestDefault(connection.get(), &destination, info.get(), "media");
        const auto* name = default_media ? ippGetString(default_media, 0, nullptr) : nullptr;
        if (!name) {
            throw std::invalid_argument("print destination requires an explicit media ID");
        }
        resolved.media = DeviceMedia{name};
    }
    cups_size_t media{};
    if (!cupsGetDestMediaByName(connection.get(), &destination, info.get(), resolved.media->id.c_str(),
                               0, &media) || media.width <= 0 || media.length <= 0) {
        throw std::invalid_argument("print destination has no usable size for the selected stock");
    }
    return std::make_unique<CupsJob>(destination, impl_->rasterizer, impl_->title, std::move(resolved), media);
}

} // namespace quoinstone::postscript::examples
