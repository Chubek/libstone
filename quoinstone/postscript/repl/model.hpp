#pragma once

#include "syntax.hpp"

#include <postscript/repl.hpp>

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>

namespace quoinstone::postscript::repl {

using Tone = ReplMessageTone;
using Message = ReplMessage;

struct Tab {
    Tab(std::string title, const ReplOptions& options, ReplPreview::PageObserver on_page);
    void remember(std::string source);
    void recall(bool older);

    std::string title;
    std::string draft;
    std::size_t cursor = 0;
    std::size_t scroll = 0;
    std::deque<Message> transcript;
    ReplPreview preview;
    bool preview_visible = true;
    Session session;

private:
    std::deque<std::string> history_;
    std::size_t history_index_ = 0;
    std::string saved_draft_;
    std::size_t saved_cursor_ = 0;
};

struct Completions {
    std::size_t begin = 0, end = 0;
    std::vector<std::string> words;
};

class Workspace {
public:
    explicit Workspace(const ReplOptions& options);
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;
    Tab& active() { return *tabs[selected]; }
    const Tab& active() const { return *tabs[selected]; }
    ReplTabStatus open_tab(std::string_view title);
    ReplTabStatus select_tab(std::string_view title);
    ReplTabStatus rename_tab(std::string_view title);
    ReplTabStatus close_tab();
    void move_tab(bool right);
    std::optional<Result> submit();
    void report(Tone tone, std::string text);
    Completions complete(const Tab& tab) const;

    std::vector<std::unique_ptr<Tab>> tabs;
    std::size_t selected = 0;
    bool quit = false;
    bool failed = false;
    std::function<void(const Message&)> on_message;
    std::set<std::string, std::less<>> operators;

private:
    void add_tab(std::string title);
    void directive(std::string_view source);
    bool tab_name_available(std::string_view title, const Tab* except = nullptr) const;
    ReplOptions options_;
};

/// Escape controls and invalid UTF-8 before sending user/guest text to a terminal.
std::string display_text(std::string_view text, std::size_t limit = std::string_view::npos);

} // namespace quoinstone::postscript::repl
