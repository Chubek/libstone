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

} // namespace

Tab::Tab(std::string name, const ReplOptions& options)
    : title(std::move(name)), preview(options.rasterizer, options.session.output),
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
    tabs.push_back(std::make_unique<Tab>("main", options));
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
        text += " [truncated]";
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

void Workspace::submit() {
    auto& tab = active();
    auto source = std::exchange(tab.draft, {});
    tab.cursor = tab.scroll = 0;
    if (trim(source).empty()) return;
    tab.remember(source);
    report(Tone::input, source);
    if (is_directive(source)) {
        directive(trim(source));
        return;
    }

    const auto pages_before = tab.preview.page_count();
    try {
        const auto result = tab.session.evaluate(source);
        if (!result.error.empty())
            report(Tone::error, result.error + " at byte " + std::to_string(result.offset));
        else
            report(Tone::normal, result.stack.empty() ? "stack: (empty)" : "stack: " + result.stack);
    } catch (const std::exception& error) {
        report(Tone::error, error.what());
    }
    if (tab.preview.page_count() != pages_before) {
        report(Tone::notice, "Recorded page " + std::to_string(tab.preview.page_count()));
        if (!tab.preview.error().empty()) report(Tone::error, "Preview: " + tab.preview.error());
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
        valid = parsed->params.empty() && parsed->value && valid_title(*parsed->value);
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

    auto& tab = active();
    switch (command->action) {
    case Action::help:
        for (const auto& entry : commands)
            report(Tone::notice, std::string(entry.usage) + "  " + std::string(entry.description));
        break;
    case Action::tab:
        if (tabs.size() == 32) report(Tone::error, "The workspace already has 32 tabs.");
        else if (!tab_name_available(title)) report(Tone::error, "Tab already exists: " + title);
        else {
            tabs.push_back(std::make_unique<Tab>(title, options_));
            selected = tabs.size() - 1;
            report(Tone::notice, "Opened tab " + title);
        }
        break;
    case Action::switch_tab: {
        const auto found = std::find_if(tabs.begin(), tabs.end(),
            [&](const auto& candidate) { return candidate->title == title; });
        if (found == tabs.end()) report(Tone::error, "No tab named " + title);
        else {
            selected = static_cast<std::size_t>(found - tabs.begin());
            report(Tone::notice, "Selected tab " + title);
        }
        break;
    }
    case Action::rename:
        if (!tab_name_available(title, &tab)) report(Tone::error, "Tab already exists: " + title);
        else {
            tab.title = title;
            report(Tone::notice, "Renamed tab to " + title);
        }
        break;
    case Action::close:
        if (tabs.size() == 1) report(Tone::error, "Use {!quit} to leave the last tab.");
        else {
            title = tab.title;
            tabs.erase(tabs.begin() + static_cast<std::ptrdiff_t>(selected));
            selected = std::min(selected, tabs.size() - 1);
            report(Tone::notice, "Closed tab " + title);
        }
        break;
    case Action::clear:
        tab.transcript.clear();
        break;
    case Action::reset:
        tab.session.reset();
        tab.preview.clear();
        report(Tone::notice, "Session reset.");
        break;
    case Action::preview:
        tab.preview_visible = visible;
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

std::string display_text(std::string_view text) {
    std::string result;
    for (const auto c : ttytk::utf8::decode(text)) {
        if (c == '\t') result += "    ";
        else if ((c < 32 && c != '\n') || (c >= 127 && c <= 159)) {
            constexpr std::string_view hex = "0123456789abcdef";
            result += "\\x";
            result += hex[c / 16];
            result += hex[c % 16];
        } else result += ttytk::utf8::encode(c);
    }
    return result;
}

} // namespace quoinstone::postscript::repl

namespace quoinstone::postscript {

int run_repl_batch(std::istream& input, std::ostream& output, const ReplOptions& options) {
    repl::Workspace workspace(options);
    workspace.on_message = [&](const repl::Message& message) {
        if (message.tone == repl::Tone::input) return;
        if (message.tone == repl::Tone::error) output << "error: ";
        output << repl::display_text(message.text) << '\n';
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
