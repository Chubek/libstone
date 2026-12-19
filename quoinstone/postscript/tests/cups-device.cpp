#include "../examples/cups-device.hpp"

#undef NDEBUG
#include <cassert>
#include <iostream>
#include <stdexcept>

namespace {

using namespace quoinstone::postscript;

class FixtureRasterizer final : public Rasterizer {
public:
    RasterPage rasterize(const RecordedPage& page) override {
        assert(page.marks.size() == 1);
        ++pages;
        return {2, 1, {255, 0, 0, 255, 0, 0, 255, 128}};
    }

    std::size_t pages = 0;
};

} // namespace

// Use a disposable IPP destination: the successful case submits two pages.
int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: cups-device-test <disposable-ipp-printer-uri>\n";
        return 2;
    }
    auto* destination = cupsGetDestWithURI("postscript-test", argv[1]);
    if (!destination) {
        std::cerr << cupsLastErrorString() << '\n';
        return 1;
    }
    const auto free_destination = [](cups_dest_t* dest) { cupsFreeDests(1, dest); };
    const std::unique_ptr<cups_dest_t, decltype(free_destination)> owned(destination, free_destination);
    FixtureRasterizer rasterizer;
    examples::CupsDeviceDriver driver(*destination, rasterizer, "PostScript SDK fixture");
    DeviceJobOptions options;
    options.media = DeviceMedia{"na_letter_8.5x11in"};
    validate_device_job(driver.capabilities(), options);

    auto unsupported = options;
    unsupported.finishing = {{FinishingOperation::staple, {}}};
    DeviceJobSink rejected(driver, unsupported);
    try {
        submit_device_document(rejected, "showpage");
        assert(false && "unsupported finishing should fail");
    } catch (const std::invalid_argument&) {
        assert(rejected.state() == DeviceJobState::failed && rasterizer.pages == 0);
    }

    DeviceJobSink wrong_stock(driver, options);
    try {
        submit_device_document(wrong_stock, "<< /PageSize [100 200] >> setpagedevice showpage");
        assert(false && "rasterizer should not be called for the wrong stock");
    } catch (const std::invalid_argument&) {
        assert(wrong_stock.state() == DeviceJobState::failed && rasterizer.pages == 0);
    }

    DeviceJobSink abandoned(driver, options);
    auto result = submit_device_document(abandoned, "0 0 10 10 rectfill showpage unknown_operator");
    assert(result.error == "undefined" && abandoned.state() == DeviceJobState::cancelled);
    assert(rasterizer.pages == 1);

    DeviceJobSink complete(driver, options);
    result = submit_device_document(complete, "2 { 0 0 10 10 rectfill showpage } repeat");
    assert(result.error.empty() && complete.state() == DeviceJobState::finished);
    assert(rasterizer.pages == 3);
}
