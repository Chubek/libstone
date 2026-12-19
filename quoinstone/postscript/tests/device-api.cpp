#include <postscript/device.hpp>

#undef NDEBUG
#include <cassert>
#include <stdexcept>

namespace {

using namespace quoinstone::postscript;

enum class Failure { none, open, no_job, page, finish };

struct JobLog {
    std::size_t opens = 0;
    std::vector<std::size_t> pages;
    DevicePageFormat format = DevicePageFormat::recorded;
    std::size_t finishes = 0;
    std::size_t cancels = 0;
    double width_points = 0;
    RasterPage raster{};
};

class MockJob final : public DeviceJob {
public:
    MockJob(JobLog& log, Failure failure) : log_(log), failure_(failure) {}

    void write_recorded_page(std::size_t number, const RecordedPage& page) override {
        record(number, DevicePageFormat::recorded);
        log_.width_points = page.width_points;
    }

    void write_raster_page(std::size_t number, const RasterPage& page) override {
        record(number, DevicePageFormat::rgba_raster);
        log_.raster = page;
    }

    void write_logical_page(std::size_t number) override {
        record(number, DevicePageFormat::logical_page);
    }

    void finish() override {
        ++log_.finishes;
        if (failure_ == Failure::finish) {
            throw std::runtime_error("finish failed");
        }
    }

    void cancel() noexcept override {
        ++log_.cancels;
    }

private:
    void record(std::size_t number, DevicePageFormat format) {
        if (failure_ == Failure::page) {
            throw std::runtime_error("page failed");
        }
        log_.pages.push_back(number);
        log_.format = format;
    }

    JobLog& log_;
    Failure failure_;
};

class MockDriver final : public DeviceDriver {
public:
    DeviceCapabilities capabilities() const override {
        return {{DevicePageFormat::recorded, DevicePageFormat::rgba_raster,
                 DevicePageFormat::logical_page},
                {DuplexMode::simplex, DuplexMode::long_edge},
                {{"plain-letter"}},
                3,
                {{FinishingOperation::saddle_stitch, "booklet"}, {FinishingOperation::trim, {}}}};
    }

    void validate_job_options(const DeviceJobOptions& options) const override {
        if (!options.finishing.empty() && options.duplex == DuplexMode::simplex) {
            throw std::invalid_argument("the mock only finishes duplex documents");
        }
    }

    std::unique_ptr<DeviceJob> begin_job(const DeviceJobOptions& options) override {
        ++log.opens;
        opened_options = options;
        if (failure == Failure::open) {
            throw std::runtime_error("open failed");
        }
        if (failure == Failure::no_job) {
            return nullptr;
        }
        return std::make_unique<MockJob>(log, failure);
    }

    JobLog log;
    DeviceJobOptions opened_options;
    Failure failure = Failure::none;
};

class MockRasterizer final : public Rasterizer {
public:
    RasterPage rasterize(const RecordedPage&) override {
        if (fail) {
            throw std::runtime_error("rasterization failed");
        }
        return raster;
    }

    bool fail = false;
    RasterPage raster{1, 1, {12, 34, 56, 255}};
};

template <typename Exception, typename Operation>
void expect_throws(Operation operation, const char* message = nullptr) {
    try {
        operation();
        assert(false && "expected an exception");
    } catch (const Exception& error) {
        assert(!message || std::string(error.what()) == message);
    }
}

void check_options() {
    MockDriver driver;
    const auto capabilities = driver.capabilities();
    DeviceJobOptions options;
    options.media = DeviceMedia{"plain-letter"};
    options.duplex = DuplexMode::long_edge;
    options.copies = 3;
    options.finishing = {{FinishingOperation::saddle_stitch, "booklet"},
                         {FinishingOperation::trim, {}}};
    validate_device_job(capabilities, options);

    auto invalid = options;
    invalid.page_format = static_cast<DevicePageFormat>(99);
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid = options;
    invalid.duplex = DuplexMode::short_edge;
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid = options;
    invalid.media = DeviceMedia{"photo-letter"};
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid.media = DeviceMedia{};
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid = options;
    invalid.copies = 0;
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid.copies = 4;
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid = options;
    invalid.finishing.front().operation = FinishingOperation::perfect_bind;
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid = options;
    invalid.finishing.front().profile.clear();
    expect_throws<std::invalid_argument>([&] { validate_device_job(capabilities, invalid); });
    invalid = options;
    invalid.duplex = DuplexMode::simplex;
    DeviceJobSink rejected(driver, invalid);
    expect_throws<std::invalid_argument>([&] { rejected.begin_job(); },
                                         "the mock only finishes duplex documents");
    assert(driver.log.opens == 0 && rejected.state() == DeviceJobState::failed);

    DeviceJobSink accepted(driver, options);
    accepted.begin_job();
    assert(driver.opened_options.media->id == "plain-letter");
    assert(driver.opened_options.duplex == DuplexMode::long_edge);
    assert(driver.opened_options.copies == 3);
    assert(driver.opened_options.finishing.size() == 2);
    assert(driver.opened_options.finishing[0].profile == "booklet");
    assert(driver.opened_options.finishing[1].operation == FinishingOperation::trim);
    accepted.finish();
}

void check_delivery(const RecordedPage& page) {
    MockDriver driver;
    {
        DeviceJobOptions options;
        options.copies = 2;
        DeviceJobSink sink(driver, options);
        OutputSink& output = sink;
        assert(driver.log.opens == 0 && sink.state() == DeviceJobState::ready);
        expect_throws<std::logic_error>([&] { output.write_page(page); });
        expect_throws<std::logic_error>([&] { sink.finish(); });
        sink.begin_job();
        expect_throws<std::logic_error>([&] { sink.begin_job(); });
        output.write_page(page);
        output.write_page(page);
        assert((driver.log.pages == std::vector<std::size_t>{1, 2}));
        assert(driver.log.format == DevicePageFormat::recorded);
        assert(driver.log.width_points == page.width_points);
        sink.finish();
        sink.cancel();
        assert(sink.state() == DeviceJobState::finished);
        expect_throws<std::logic_error>([&] { output.write_page(page); });
        expect_throws<std::logic_error>([&] { sink.finish(); });
    }
    assert(driver.log.finishes == 1 && driver.log.cancels == 0);

    DeviceJobOptions options;
    options.page_format = DevicePageFormat::logical_page;
    DeviceJobSink logical(driver, options);
    logical.begin_job();
    logical.write_page(page);
    assert(driver.log.pages.back() == 1 && driver.log.format == DevicePageFormat::logical_page);
    logical.cancel();
    logical.cancel();
    expect_throws<std::logic_error>([&] { logical.finish(); });
    assert(logical.state() == DeviceJobState::cancelled && driver.log.cancels == 1);
}

void check_failures(const RecordedPage& page) {
    MockDriver driver;
    {
        DeviceJobSink sink(driver);
        sink.cancel();
        expect_throws<std::logic_error>([&] { sink.begin_job(); });
    }
    assert(driver.log.opens == 0 && driver.log.cancels == 0);
    {
        DeviceJobSink sink(driver);
        sink.begin_job();
    }
    assert(driver.log.cancels == 1);

    driver.failure = Failure::open;
    DeviceJobSink bad_open(driver);
    expect_throws<std::runtime_error>([&] { bad_open.begin_job(); }, "open failed");
    assert(bad_open.state() == DeviceJobState::failed && driver.log.cancels == 1);

    driver.failure = Failure::no_job;
    DeviceJobSink missing_job(driver);
    expect_throws<std::runtime_error>([&] { missing_job.begin_job(); },
                                      "driver returned no device job");
    assert(missing_job.state() == DeviceJobState::failed && driver.log.cancels == 1);

    driver.failure = Failure::page;
    DeviceJobSink bad_page(driver);
    bad_page.begin_job();
    expect_throws<std::runtime_error>([&] { bad_page.write_page(page); }, "page failed");
    assert(bad_page.state() == DeviceJobState::failed && driver.log.cancels == 2);
    expect_throws<std::logic_error>([&] { bad_page.write_page(page); });
    expect_throws<std::logic_error>([&] { bad_page.finish(); });
    bad_page.cancel();
    assert(driver.log.cancels == 2);

    driver.failure = Failure::finish;
    DeviceJobSink bad_finish(driver);
    bad_finish.begin_job();
    bad_finish.write_page(page);
    expect_throws<std::runtime_error>([&] { bad_finish.finish(); }, "finish failed");
    assert(bad_finish.state() == DeviceJobState::failed && driver.log.cancels == 3);
}

void check_raster(const RecordedPage& page) {
    MockDriver driver;
    DeviceJobOptions options;
    options.page_format = DevicePageFormat::rgba_raster;
    DeviceJobSink missing_rasterizer(driver, options);
    expect_throws<std::invalid_argument>([&] { missing_rasterizer.begin_job(); });
    assert(driver.log.opens == 0);

    MockRasterizer rasterizer;
    DeviceJobSink raster(driver, options, &rasterizer);
    raster.begin_job();
    raster.write_page(page);
    raster.finish();
    assert(driver.log.format == DevicePageFormat::rgba_raster);
    assert(driver.log.raster.width == 1 && driver.log.raster.height == 1);
    assert(driver.log.raster.rgba == rasterizer.raster.rgba);

    rasterizer.raster.rgba.clear();
    DeviceJobSink invalid_raster(driver, options, &rasterizer);
    invalid_raster.begin_job();
    expect_throws<std::invalid_argument>([&] { invalid_raster.write_page(page); });
    assert(invalid_raster.state() == DeviceJobState::failed);
    assert(driver.log.pages.size() == 1 && driver.log.cancels == 1);

    rasterizer.fail = true;
    DeviceJobSink failed_rasterization(driver, options, &rasterizer);
    failed_rasterization.begin_job();
    expect_throws<std::runtime_error>([&] { failed_rasterization.write_page(page); },
                                      "rasterization failed");
    assert(failed_rasterization.state() == DeviceJobState::failed);
    assert(driver.log.pages.size() == 1 && driver.log.cancels == 2);
}

void check_interpreted_document() {
    MockDriver driver;
    DeviceJobSink rejected(driver);
    expect_throws<std::invalid_argument>([&] {
        submit_device_document(rejected, "showpage", {1024, nullptr, &rejected});
    });
    assert(rejected.state() == DeviceJobState::ready && driver.log.opens == 0);

    DeviceJobSink complete(driver);
    auto result = submit_device_document(
        complete, "<< /PageSize [100 200] >> setpagedevice 0 0 10 10 rectfill showpage showpage");
    assert(result.error.empty());
    assert(complete.state() == DeviceJobState::finished);
    assert((driver.log.pages == std::vector<std::size_t>{1, 2}));
    assert(driver.log.width_points == 100 && driver.log.finishes == 1 && driver.log.cancels == 0);

    DeviceJobSink bad_document(driver);
    result = submit_device_document(bad_document, "showpage unknown_operator showpage");
    assert(result.error == "undefined" && result.offset == 9);
    assert(bad_document.state() == DeviceJobState::cancelled);
    assert((driver.log.pages == std::vector<std::size_t>{1, 2, 1}));
    assert(driver.log.finishes == 1 && driver.log.cancels == 1);

    driver.failure = Failure::page;
    DeviceJobSink bad_delivery(driver);
    expect_throws<std::runtime_error>([&] { submit_device_document(bad_delivery, "showpage"); },
                                      "page failed");
    assert(bad_delivery.state() == DeviceJobState::failed);
    assert(driver.log.finishes == 1 && driver.log.cancels == 2);

    auto options = DeviceJobOptions{};
    options.media = DeviceMedia{"unsupported"};
    DeviceJobSink bad_options(driver, options);
    expect_throws<std::invalid_argument>([&] { submit_device_document(bad_options, "showpage"); });
    assert(bad_options.state() == DeviceJobState::failed);
    assert(driver.log.opens == 3 && driver.log.cancels == 2);
}

} // namespace

int main() {
    const RecordedPage page{};
    check_options();
    check_delivery(page);
    check_failures(page);
    check_raster(page);
    check_interpreted_document();
}
