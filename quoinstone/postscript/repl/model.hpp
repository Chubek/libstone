#pragma once

#include "syntax.hpp"

#include <postscript/repl.hpp>

#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <set>

namespace quoinstone::postscript::repl {

enum class Tone { input, normal, notice, error };

struct Message {
    Tone tone;
    std::string text;
};

struct Tab {
    Tab(std::string title, const ReplOptions& options);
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
    Tab& active() { return *tabs[selected]; }
    void move_tab(bool right);
    void submit();
    void report(Tone tone, std::string text);
    Completions complete(const Tab& tab) const;

    std::vector<std::unique_ptr<Tab>> tabs;
    std::size_t selected = 0;
    bool quit = false;
    bool failed = false;
    std::function<void(const Message&)> on_message;
    std::set<std::string, std::less<>> operators;

private:
    void directive(std::string_view source);
    bool tab_name_available(std::string_view title, const Tab* except = nullptr) const;
    ReplOptions options_;
};

/// Escape controls and invalid UTF-8 before sending user/guest text to a terminal.
std::string display_text(std::string_view text);

} // namespace quoinstone::postscript::repl
