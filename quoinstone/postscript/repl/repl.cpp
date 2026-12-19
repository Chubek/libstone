#include "model.hpp"

#include <postscript/interpreter.hpp>
#include <postscript/operator.hpp>
#include <ccamr/parser.hpp>
#include <TTyTk/TTyTk-Encoding.hpp>

#include <algorithm>
#include <array>
#include <istream>
#include <limits>
#include <ostream>
#include <stdexcept>
#include <utility>

namespace quoinstone::postscript::repl {
namespace {

enum class Action { help, tab, switch_tab, rename, close, clear, reset, preview, quit };
enum class Payload { none, title, toggle };

constexpr std::string_view stdout_label = "stdout: ";
constexpr std::string_view truncated = " [truncated]";

struct Command {
    std::string_view name, usage, description;
    Action action;
    Payload payload = Payload::none;
};

constexpr std::array commands{
    Command{"help", "{!help}", "Show this command list.", Action::help},
    Command{"tab", "{!tab:\"name\"}", "Open an independent session.", Action::tab, Payload::title},
    Command{"switch", "{!switch:\"name\"}", "Select a session by name.", Action::switch_tab, Payload::title},
    Command{"rename", "{!rename:\"name\"}", "Rename the current tab.", Action::rename, Payload::title},
    Command{"close", "{!close}", "Close the current tab.", Action::close},
    Command{"clear", "{!clear}", "Clear this tab's output.", Action::clear},
    Command{"reset", "{!reset}", "Reset this tab's interpreter and page preview.", Action::reset},
    Command{"preview", "{!preview:(on)} or {!preview:(off)}", "Show or hide the preview pane.",
            Action::preview, Payload::toggle},
    Command{"quit", "{!quit}", "Leave the REPL.", Action::quit}
};

SessionOptions with_sink(SessionOptions options, OutputSink* sink) {
    options.output = sink;
    return options;
}

bool valid_title(std::string_view title) {
    if (title.empty() || title.size() > 64 || trim(title) != title || !ttytk::utf8::validate(title))
        return false;
    const auto scalars = ttytk::utf8::decode(title);
    return std::none_of(scalars.begin(), scalars.end(), [](char32_t c) {
        return c < 32 || (c >= 127 && c <= 159);
    });
}

std::string tab_error(ReplTabStatus status, const Command& command, const std::string& title) {
    switch (status) {
    case ReplTabStatus::ok: return {};
    case ReplTabStatus::invalid_name: return "Usage: " + std::string(command.usage);
    case ReplTabStatus::duplicate_name: return "Tab already exists: " + title;
    case ReplTabStatus::not_found: return "No tab named " + title;
    case ReplTabStatus::tab_limit: return "The workspace already has 32 tabs.";
    case ReplTabStatus::last_tab: return "Use {!quit} to leave the last tab.";
    }
    return {};
}

} // namespace

Tab::Tab(std::string name, const ReplOptions& options, ReplPreview::PageObserver on_page)
    : title(std::move(name)), preview(options.rasterizer, options.session.output, std::move(on_page)),
      session(with_sink(options.session, &preview)) {}

void Tab::remember(std::string source) {
    if (history_.empty() || source != history_.back()) {
        if (history_.size() == 100) history_.pop_front();
        history_.push_back(std::move(source));
    }
    history_index_ = history_.size();
    saved_draft_.clear();
    saved_cursor_ = 0;
}

void Tab::recall(bool older) {
    if (older) {
        if (history_index_ == 0) return;
        if (history_index_ == history_.size()) {
            saved_draft_ = draft;
            saved_cursor_ = cursor;
        }
        --history_index_;
    } else {
        if (history_index_ == history_.size()) return;
        ++history_index_;
    }
    if (history_index_ == history_.size()) {
        draft = saved_draft_;
        cursor = saved_cursor_;
    } else {
        draft = history_[history_index_];
        cursor = draft.size();
    }
}

Workspace::Workspace(const ReplOptions& options) : options_(options) {
    const auto builtin = builtin_operator_names();
    operators.insert(builtin.begin(), builtin.end());
    if (options.session.operators) {
        const auto catalog = options.session.operators->catalog();
        for (const auto& entry : catalog.entries()) operators.insert(entry.name);
    }
    operators.insert(options.completion_words.begin(), options.completion_words.end());
    add_tab("main");
}

void Workspace::add_tab(std::string title) {
    tabs.push_back(std::make_unique<Tab>(std::move(title), options_, [this](const ReplPreview& preview) {
        report(Tone::notice, "Recorded page " + std::to_string(preview.page_count()));
        if (!preview.error().empty()) report(Tone::error, "Preview: " + preview.error());
    }));
    selected = tabs.size() - 1;
}

ReplTabStatus Workspace::open_tab(std::string_view title) {
    if (!valid_title(title)) return ReplTabStatus::invalid_name;
    if (tabs.size() == 32) return ReplTabStatus::tab_limit;
    if (!tab_name_available(title)) return ReplTabStatus::duplicate_name;
    add_tab(std::string(title));
    return ReplTabStatus::ok;
}

ReplTabStatus Workspace::select_tab(std::string_view title) {
    if (!valid_title(title)) return ReplTabStatus::invalid_name;
    const auto found = std::find_if(tabs.begin(), tabs.end(),
        [&](const auto& candidate) { return candidate->title == title; });
    if (found == tabs.end()) return ReplTabStatus::not_found;
    selected = static_cast<std::size_t>(found - tabs.begin());
    return ReplTabStatus::ok;
}

ReplTabStatus Workspace::rename_tab(std::string_view title) {
    if (!valid_title(title)) return ReplTabStatus::invalid_name;
    auto& tab = active();
    if (!tab_name_available(title, &tab)) return ReplTabStatus::duplicate_name;
    tab.title = title;
    return ReplTabStatus::ok;
}

ReplTabStatus Workspace::close_tab() {
    if (tabs.size() == 1) return ReplTabStatus::last_tab;
    tabs.erase(tabs.begin() + static_cast<std::ptrdiff_t>(selected));
    selected = std::min(selected, tabs.size() - 1);
    return ReplTabStatus::ok;
}

void Workspace::move_tab(bool right) {
    if (right) selected = (selected + 1) % tabs.size();
    else selected = (selected + tabs.size() - 1) % tabs.size();
}

void Workspace::report(Tone tone, std::string text) {
    if (tone == Tone::error) failed = true;
    auto& transcript = active().transcript;
    if (text.size() > input_limit) {
        text.resize(input_limit);
        text += truncated;
    }
    if (transcript.size() == 200) transcript.pop_front();
    transcript.push_back({tone, std::move(text)});
    if (on_message) on_message(transcript.back());
}

bool Workspace::tab_name_available(std::string_view title, const Tab* except) const {
    return std::none_of(tabs.begin(), tabs.end(), [&](const auto& tab) {
        return tab.get() != except && tab->title == title;
    });
}

std::optional<Result> Workspace::submit() {
    auto& tab = active();
    auto source = std::exchange(tab.draft, {});
    tab.cursor = tab.scroll = 0;
    if (trim(source).empty()) return std::nullopt;
    tab.remember(source);
    report(Tone::input, source);
    if (is_directive(source)) {
        directive(trim(source));
        return std::nullopt;
    }

    try {
        auto result = tab.session.evaluate(source);
        if (!result.stdout_bytes.empty()) {
            report(Tone::guest_output, std::string(stdout_label) +
                display_text(result.stdout_bytes, input_limit - stdout_label.size() - truncated.size()));
        }
        if (!result.error.empty())
            report(Tone::error, result.error + " at byte " + std::to_string(result.offset));
        else
            report(Tone::normal, result.stack.empty() ? "stack: (empty)" : "stack: " + result.stack);
        return result;
    } catch (const std::exception& error) {
        report(Tone::error, error.what());
        return std::nullopt;
    }
}

void Workspace::directive(std::string_view source) {
    std::optional<ccamr::Directive> parsed;
    try {
        parsed = ccamr::Parser::leading_directive(source);
    } catch (const ccamr::Error& error) {
        report(Tone::error, std::string("Invalid directive: ") + error.what());
        return;
    }
    if (!parsed || parsed->span.end.offset != source.size() || !parsed->target.empty()) {
        report(Tone::error, "Expected exactly one standalone directive without a #target.");
        return;
    }

    const auto command = std::find_if(commands.begin(), commands.end(),
        [&](const Command& candidate) { return candidate.name == parsed->name; });
    if (command == commands.end()) {
        report(Tone::error, "Unknown directive: " + parsed->name + " (try {!help})");
        return;
    }

    const auto colon = source.find(':');
    std::string title;
    bool visible = false;
    bool valid = false;
    switch (command->payload) {
    case Payload::none: {
        valid = parsed->params.empty() && !parsed->value;
        if (valid && colon != std::string_view::npos) {
            const auto tokens = ccamr::lex(source);
            valid = std::none_of(tokens.begin(), tokens.end(), [](const auto& token) {
                return token.kind == ccamr::TokenKind::colon;
            });
        }
        break;
    }
    case Payload::title:
        valid = parsed->params.empty() && parsed->value;
        if (valid) title = *parsed->value;
        break;
    case Payload::toggle:
        valid = !parsed->value && parsed->params.size() == 1 &&
                (parsed->params.front() == "on" || parsed->params.front() == "off");
        visible = valid && parsed->params.front() == "on";
        break;
    }
    if (!valid) {
        report(Tone::error, "Usage: " + std::string(command->usage));
        return;
    }

    const auto report_tab_action = [&](ReplTabStatus status, std::string notice) {
        if (status == ReplTabStatus::ok) report(Tone::notice, std::move(notice));
        else report(Tone::error, tab_error(status, *command, title));
    };
    switch (command->action) {
    case Action::help:
        for (const auto& entry : commands)
            report(Tone::notice, std::string(entry.usage) + "  " + std::string(entry.description));
        break;
    case Action::tab:
        report_tab_action(open_tab(title), "Opened tab " + title);
        break;
    case Action::switch_tab:
        report_tab_action(select_tab(title), "Selected tab " + title);
        break;
    case Action::rename:
        report_tab_action(rename_tab(title), "Renamed tab to " + title);
        break;
    case Action::close:
        title = active().title;
        report_tab_action(close_tab(), "Closed tab " + title);
        break;
    case Action::clear:
        active().transcript.clear();
        break;
    case Action::reset:
        active().session.reset();
        active().preview.clear();
        report(Tone::notice, "Session reset.");
        break;
    case Action::preview:
        active().preview_visible = visible;
        report(Tone::notice, visible ? "Preview shown." : "Preview hidden.");
        break;
    case Action::quit:
        quit = true;
        break;
    }
}

Completions Workspace::complete(const Tab& tab) const {
    Completions result;
    if (is_directive(tab.draft)) {
        const auto prefix_start = tab.draft.find("{!") + 2;
        const auto end = tab.draft.find_first_not_of("abcdefghijklmnopqrstuvwxyz", prefix_start);
        result.begin = prefix_start;
        result.end = end == std::string::npos ? tab.draft.size() : end;
        if (tab.cursor < result.begin || tab.cursor > result.end) return result;
        const auto prefix = std::string_view(tab.draft).substr(result.begin, tab.cursor - result.begin);
        for (const auto& command : commands)
            if (command.name.starts_with(prefix)) result.words.emplace_back(command.name);
    } else {
        for (const auto& span : analyze(tab.draft).spans) {
            if (span.kind != Syntax::word || tab.cursor <= span.begin || tab.cursor > span.end) continue;
            result.begin = span.begin;
            result.end = span.end;
            const auto prefix = std::string_view(tab.draft).substr(span.begin, tab.cursor - span.begin);
            for (auto it = operators.lower_bound(prefix); it != operators.end() && it->starts_with(prefix); ++it)
                result.words.push_back(*it);
            break;
        }
    }
    return result;
}

std::string display_text(std::string_view text, std::size_t limit) {
    std::string result;
    for (std::size_t at = 0; at < text.size();) {
        const auto scalar = ttytk::detail::decode_utf8_scalar(text, at);
        const auto c = scalar.valid ? scalar.value : static_cast<unsigned char>(text[at]);
        const auto size = scalar.valid ? scalar.length : 1;
        auto display = text.substr(at, size);
        std::array<char, 4> escaped;
        if (c == '\t') display = "    ";
        else if (!scalar.valid || (c < 32 && c != '\n') || (c >= 127 && c <= 159)) {
            constexpr std::string_view hex = "0123456789abcdef";
            escaped = {'\\', 'x', hex[c / 16], hex[c % 16]};
            display = std::string_view(escaped.data(), escaped.size());
        }
        if (display.size() > limit - result.size()) {
            result += truncated;
            break;
        }
        result += display;
        at += size;
    }
    return result;
}

} // namespace quoinstone::postscript::repl

namespace quoinstone::postscript {

struct ReplWorkspace::Impl {
    explicit Impl(const ReplOptions& options) : workspace(options) {}
    repl::Workspace workspace;
};

ReplWorkspace::ReplWorkspace(const ReplOptions& options) : impl_(std::make_unique<Impl>(options)) {}
ReplWorkspace::~ReplWorkspace() = default;

std::vector<std::string> ReplWorkspace::tab_names() const {
    std::vector<std::string> names;
    names.reserve(impl_->workspace.tabs.size());
    for (const auto& tab : impl_->workspace.tabs) names.push_back(tab->title);
    return names;
}

std::string ReplWorkspace::active_tab() const {
    return impl_->workspace.active().title;
}

ReplTabStatus ReplWorkspace::open_tab(std::string_view name) {
    return impl_->workspace.open_tab(name);
}

ReplTabStatus ReplWorkspace::select_tab(std::string_view name) {
    return impl_->workspace.select_tab(name);
}

ReplTabStatus ReplWorkspace::rename_tab(std::string_view name) {
    return impl_->workspace.rename_tab(name);
}

ReplTabStatus ReplWorkspace::close_tab() {
    return impl_->workspace.close_tab();
}

void ReplWorkspace::submit(std::string_view source) {
    submit_with_result(source);
}

std::optional<Result> ReplWorkspace::submit_with_result(std::string_view source) {
    auto& workspace = impl_->workspace;
    if (workspace.quit) return std::nullopt;
    if (source.size() > repl::input_limit) {
        workspace.report(repl::Tone::error, "Input exceeds 64 KiB.");
        return std::nullopt;
    }
    workspace.active().draft = source;
    return workspace.submit();
}

bool ReplWorkspace::quit_requested() const noexcept {
    return impl_->workspace.quit;
}

bool ReplWorkspace::failed() const noexcept {
    return impl_->workspace.failed;
}

std::vector<ReplMessage> ReplWorkspace::transcript() const {
    const auto& messages = impl_->workspace.active().transcript;
    return {messages.begin(), messages.end()};
}

ReplPreviewView ReplWorkspace::preview() const noexcept {
    const auto& tab = impl_->workspace.active();
    const auto& preview = tab.preview;
    const auto& raster = preview.raster();
    return {preview.page_count(), raster ? &*raster : nullptr, preview.error(), tab.preview_visible};
}

int run_repl_batch(std::istream& input, std::ostream& output, const ReplOptions& options) {
    repl::Workspace workspace(options);
    workspace.on_message = [&](const repl::Message& message) {
        if (message.tone == repl::Tone::input) return;
        if (message.tone == repl::Tone::error) output << "error: ";
        output << repl::display_text(message.text);
        if (message.tone != repl::Tone::guest_output || !message.text.ends_with('\n')) output << '\n';
    };

    std::array<char, repl::input_limit + 2> buffer{};
    while (!workspace.quit && input) {
        input.getline(buffer.data(), buffer.size());
        const auto count = static_cast<std::size_t>(input.gcount());
        if (count == 0 || input.bad()) break;
        auto& pending = workspace.active().draft;
        if (input.fail() && !input.eof()) {
            input.clear();
            input.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
            pending.clear();
            workspace.report(repl::Tone::error, "Input exceeds 64 KiB.");
            continue;
        }
        // getline counts a consumed line separator, but does not store it.
        const auto size = input.eof() ? count : count - 1;
        if (size > repl::input_limit - pending.size()) {
            pending.clear();
            workspace.report(repl::Tone::error, "Input exceeds 64 KiB.");
            continue;
        }
        pending.append(buffer.data(), size);
        if (!repl::analyze(pending).incomplete) workspace.submit();
        else if (pending.size() < repl::input_limit) pending += '\n';
        else {
            pending.clear();
            workspace.report(repl::Tone::error, "Input exceeds 64 KiB.");
        }
    }
    if (input.bad() || (input.fail() && !input.eof()) || !output) return 2;
    if (!workspace.quit && !workspace.active().draft.empty())
        workspace.report(repl::Tone::error, "Incomplete PostScript input at end of stream.");
    return output ? (workspace.failed ? 1 : 0) : 2;
}

} // namespace quoinstone::postscript
