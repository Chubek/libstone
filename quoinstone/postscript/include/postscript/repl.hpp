#pragma once

#include <postscript/output.hpp>
#include <postscript/session.hpp>

#include <exception>
#include <iosfwd>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace quoinstone::postscript {

/// @implstring A terminal-independent output sink for displaying the latest
/// completed page. Link only Quoinstone::Postscript to use it.
class ReplPreview final : public OutputSink {
public:
    /// Both pointers are borrowed and must outlive the preview.
    explicit ReplPreview(Rasterizer* rasterizer = nullptr, OutputSink* forward = nullptr)
        : rasterizer_(rasterizer), forward_(forward) {}

    void write_page(const RecordedPage& page) override {
        if (forward_) forward_->write_page(page);
        ++page_count_;
        if (!rasterizer_) return;
        try {
            auto image = rasterizer_->rasterize(page);
            validate_raster_page(image);
            raster_ = std::move(image);
            error_.clear();
        } catch (const std::exception& error) {
            raster_.reset();
            error_ = error.what();
        }
    }

    /// Reset the preview independently of the session's interpreter state.
    void clear() {
        raster_.reset();
        error_.clear();
        page_count_ = 0;
    }

    std::size_t page_count() const noexcept { return page_count_; }
    const std::optional<RasterPage>& raster() const noexcept { return raster_; }
    const std::string& error() const noexcept { return error_; }
    bool has_rasterizer() const noexcept { return rasterizer_ != nullptr; }

private:
    Rasterizer* rasterizer_;
    OutputSink* forward_;
    std::size_t page_count_ = 0;
    std::optional<RasterPage> raster_;
    std::string error_;
};

/// @implstring Host configuration shared by the independent REPL sessions.
struct ReplOptions {
    SessionOptions session{};
    /// Optional borrowed renderer. Called synchronously for each emitted page.
    /// The terminal displays the returned RGBA pixels; it does not draw PostScript.
    Rasterizer* rasterizer = nullptr;
    /// Additional executable names for completion and highlighting.
    std::vector<std::string> completion_words;
};

/// Link Quoinstone::PostscriptRepl for the runners.
/// Run the terminal UI on standard input and output, or fall back to batch
/// mode when either stream is redirected or TERM=dumb.
int run_repl(const ReplOptions& options = {});

/// Run the same sessions and directives as a line-oriented transcript.
/// Returns 1 if an evaluation or directive fails, 2 on stream failure, else 0.
int run_repl_batch(std::istream& input, std::ostream& output,
                   const ReplOptions& options = {});

} // namespace quoinstone::postscript
