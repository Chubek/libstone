#pragma once

#include <postscript/output.hpp>
#include <postscript/session.hpp>

#include <exception>
#include <functional>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace quoinstone::postscript {

/// @implstring A terminal-independent output sink for displaying the latest
/// completed page. Link only Quoinstone::Postscript to use it.
class ReplPreview final : public OutputSink {
public:
    using PageObserver = std::function<void(const ReplPreview&)>;

    /// Both pointers are borrowed and must outlive the preview. After the
    /// optional sink accepts a page, the preview updates and the observer runs
    /// synchronously, including on rasterization failure or without a renderer.
    /// It must not reenter the preview or session. Its exceptions propagate.
    explicit ReplPreview(Rasterizer* rasterizer = nullptr, OutputSink* forward = nullptr,
                         PageObserver on_page = {})
        : rasterizer_(rasterizer), forward_(forward), on_page_(std::move(on_page)) {}

    void write_page(const RecordedPage& page) override {
        if (forward_) forward_->write_page(page);
        ++page_count_;
        if (rasterizer_) {
            try {
                auto image = rasterizer_->rasterize(page);
                validate_raster_page(image);
                raster_ = std::move(image);
                error_.clear();
            } catch (const std::exception& error) {
                raster_.reset();
                error_ = error.what();
                if (error_.empty()) error_ = "Rasterizer failed.";
            }
        }
        if (on_page_) on_page_(*this);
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
    PageObserver on_page_;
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

enum class ReplTabStatus { ok, invalid_name, duplicate_name, not_found, tab_limit, last_tab };

enum class ReplMessageTone { input, normal, notice, error, guest_output };

struct ReplMessage {
    ReplMessageTone tone;
    std::string text;
};

struct ReplPreviewView {
    std::size_t page_count;
    const RasterPage* raster;
    std::string_view error;
    bool visible;
};

/// @implstring A workbench model for hosts with their own UI. Link
/// Quoinstone::PostscriptRepl. Starts with one active tab named "main".
/// The renderer, output sink, and operator registry supplied in options are
/// borrowed for the workspace's lifetime. Do not use the workspace concurrently
/// or reenter it from the renderer or output sink.
class ReplWorkspace {
public:
    explicit ReplWorkspace(const ReplOptions& options = {});
    ~ReplWorkspace();

    ReplWorkspace(const ReplWorkspace&) = delete;
    ReplWorkspace& operator=(const ReplWorkspace&) = delete;

    /// Names in display order, and the active name. Both are snapshots.
    std::vector<std::string> tab_names() const;
    std::string active_tab() const;

    /// These actions leave the workspace unchanged on a non-ok status.
    /// Names are unique, 1–64 UTF-8 bytes, with no control characters or
    /// leading/trailing PostScript whitespace. Up to 32 tabs can be open.
    /// Opening selects the new tab; closing selects the next tab, or the
    /// previous one when closing the last tab in display order.
    ReplTabStatus open_tab(std::string_view name);
    ReplTabStatus select_tab(std::string_view name);
    ReplTabStatus rename_tab(std::string_view name);
    ReplTabStatus close_tab();

    /// Submit up to 64 KiB of complete PostScript or a runner directive such
    /// as {!reset}. Results and errors appear in the transcript. Further
    /// submissions are ignored once {!quit} has been requested.
    void submit(std::string_view source);

    /// Submit as above and return the session's result, including unmodified
    /// stdout bytes even on a PostScript error. Returns nullopt if no session
    /// result was produced (for example, for a directive or rejected input).
    std::optional<Result> submit_with_result(std::string_view source);
    bool quit_requested() const noexcept;
    /// Whether any submission has reported an error, including a preview error.
    bool failed() const noexcept;

    /// Snapshot of the active tab's most recent messages (up to 200). Guest
    /// stdout appears as escaped display text and may be truncated.
    std::vector<ReplMessage> transcript() const;
    /// The raster (null if unavailable) and error text borrow storage. Use
    /// them before submitting again, closing that tab, or destroying the workspace.
    ReplPreviewView preview() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// Link Quoinstone::PostscriptRepl for the runners.
/// Run the terminal UI on standard input and output, or fall back to batch
/// mode when either stream is redirected or TERM=dumb.
int run_repl(const ReplOptions& options = {});

/// Run the same sessions and directives as a line-oriented transcript.
/// Returns 1 if an evaluation, directive, or preview fails, 2 on stream
/// failure, else 0.
int run_repl_batch(std::istream& input, std::ostream& output,
                   const ReplOptions& options = {});

} // namespace quoinstone::postscript
