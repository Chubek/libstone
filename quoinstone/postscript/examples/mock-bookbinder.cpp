#include <postscript/device.hpp>
#include <postscript/operator.hpp>
#include <postscript/session.hpp>

#include <iostream>
#include <stdexcept>

namespace {

using namespace quoinstone::postscript;

struct BookletPlan {
    std::size_t booklets;
    std::size_t sheets_per_booklet;
};

class MockBookletJob final : public DeviceJob {
public:
    MockBookletJob(std::optional<BookletPlan>& plan, bool& active, std::size_t copies)
        : plan_(plan), active_(active), copies_(copies) {
        active_ = true;
    }

    ~MockBookletJob() override {
        active_ = false;
    }

    void write_recorded_page(std::size_t number, const RecordedPage& page) override {
        const auto label = page.metadata.find("BindingProfile");
        const auto* profile = label == page.metadata.end() ? nullptr
            : std::get_if<std::string>(&label->second.value);
        if (!profile || *profile != "booklet") {
            throw std::invalid_argument("the document must label each page for booklet binding");
        }
        if (number > 40) {
            throw std::invalid_argument("the mock saddle stitcher supports at most 40 pages");
        }
        pages_ = number;
    }

    void finish() override {
        if (pages_ == 0 || pages_ % 4 != 0) {
            throw std::invalid_argument("booklet pages must fill complete four-page signatures");
        }
        plan_ = BookletPlan{copies_, pages_ / 4};
    }

    void cancel() noexcept override {
        plan_.reset();
    }

private:
    std::optional<BookletPlan>& plan_;
    bool& active_;
    std::size_t copies_;
    std::size_t pages_ = 0;
};

class MockBookbinder final : public DeviceDriver {
public:
    DeviceCapabilities capabilities() const override {
        return {{DevicePageFormat::recorded},
                {DuplexMode::short_edge},
                {{"booklet-a4"}, {"booklet-letter"}},
                10,
                {{FinishingOperation::saddle_stitch, "booklet"}}};
    }

    void validate_job_options(const DeviceJobOptions& options) const override {
        if (options.finishing.size() != 1) {
            throw std::invalid_argument("the mock requires one saddle-stitch operation");
        }
        if (!options.media) {
            throw std::invalid_argument("the mock requires explicit booklet stock");
        }
    }

    std::unique_ptr<DeviceJob> begin_job(const DeviceJobOptions& options) override {
        if (active_) {
            throw std::runtime_error("the mock saddle stitcher is busy");
        }
        auto job = std::make_unique<MockBookletJob>(plan_, active_, options.copies);
        plan_.reset();
        return job;
    }

    const std::optional<BookletPlan>& plan() const noexcept { return plan_; }

private:
    std::optional<BookletPlan> plan_;
    bool active_ = false;
};

} // namespace

int main() {
    using namespace quoinstone::postscript;
    MockBookbinder binder;
    DeviceJobOptions options;
    options.page_format = DevicePageFormat::recorded;
    options.duplex = DuplexMode::short_edge;
    options.media = DeviceMedia{"booklet-a4"};
    options.copies = 2;
    options.finishing = {{FinishingOperation::saddle_stitch, "booklet"}};

    DeviceJobSink job(binder, options);
    OperatorRegistry operators;
    operators.add(R"lua(
{!PSCommand#apply:"bindingprofile"}
{!PSStack:"name ->"}
local function apply(vm)
  local stack, n = vm.stack, #vm.stack
  if n == 0 then return nil, "stackunderflow" end
  local name = vm.name_text(stack[n])
  if not name then return nil, "typecheck" end
  local ok, err = vm.dictionary_put(vm.output_metadata, "BindingProfile", name)
  if not ok then return nil, err end
  stack[n] = nil
  return true
end
return {name = "bindingprofile", apply = apply}
)lua");
    Session session({1024, &operators, &job});
    job.begin_job();
    const auto result = session.evaluate("/booklet bindingprofile 8 { 0 0 10 10 rectfill showpage } repeat");
    if (!result.error.empty()) {
        job.cancel();
        std::cerr << result.error << " at byte " << result.offset << '\n';
        return 1;
    }
    job.finish();

    const auto& plan = binder.plan().value();
    std::cout << plan.booklets << " booklets, " << plan.sheets_per_booklet << " sheets each\n";
}
